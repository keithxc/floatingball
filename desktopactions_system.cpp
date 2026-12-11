#include "desktopactions.h"
#include "desktopactions_helpers.h"
#ifdef Q_OS_WIN
#include "windowsnative.h"
#endif

#include <QRegularExpression>
#include <QStandardPaths>
#include <utility>

#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <limits>
#endif

namespace DesktopActions {
#ifdef Q_OS_MACOS
void macQueryVolume(std::function<void(int, bool, bool)> callback);
void macSetVolume(int percent);
void macToggleMute(std::function<void(int, bool, bool)> callback);
void macQueryBrightness(std::function<void(int, bool)> callback);
void macSetBrightness(int percent);
#endif

#ifdef Q_OS_LINUX
namespace {
using Detail::ProcessResult;

QDBusMessage brightnessMessage(const QString &method)
{
    return QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.Solid.PowerManagement"),
        QStringLiteral("/org/kde/Solid/PowerManagement/Actions/BrightnessControl"),
        QStringLiteral("org.kde.Solid.PowerManagement.Actions.BrightnessControl"), method);
}

void brightnessCall(const QString &method, std::function<void(int, bool)> callback)
{
    if (!QCoreApplication::instance()) { callback(0, false); return; }
    auto watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(brightnessMessage(method), 300),
        QCoreApplication::instance());
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                     [callback](QDBusPendingCallWatcher *done) {
        const QDBusMessage reply = done->reply();
        done->deleteLater();
        bool valid = false;
        qlonglong value = -1;
        if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1)
            value = reply.arguments().first().toLongLong(&valid);
        valid = valid && value >= 0 && value <= std::numeric_limits<int>::max();
        callback(valid ? int(value) : 0, valid);
    });
}

void linuxWriteVolume(int percent, Detail::MutationQueue::Done done)
{
    const QString wpctl = QStandardPaths::findExecutable(QStringLiteral("wpctl"));
    const QString program = wpctl.isEmpty()
        ? QStandardPaths::findExecutable(QStringLiteral("pactl")) : wpctl;
    if (program.isEmpty()) { done(); return; }
    const QString sink = wpctl.isEmpty() ? QStringLiteral("@DEFAULT_SINK@") : QStringLiteral("@DEFAULT_AUDIO_SINK@");
    const QString volumeCommand = wpctl.isEmpty() ? QStringLiteral("set-sink-volume") : QStringLiteral("set-volume");
    const QString muteCommand = wpctl.isEmpty() ? QStringLiteral("set-sink-mute") : QStringLiteral("set-mute");
    Detail::runHelper(program, {volumeCommand, sink, QStringLiteral("%1%").arg(percent)},
                      [program, sink, muteCommand, done](ProcessResult result) {
        if (!result.ok) { done(); return; }
        // Preserve Linux's existing unmute-on-slider behavior, after reducing volume.
        Detail::runHelper(program, {muteCommand, sink, QStringLiteral("0")},
                          [done](ProcessResult) { done(); });
    });
}
} // namespace
#endif

void queryVolume(std::function<void(int, bool, bool)> callback)
{
    if (!callback) return;
#ifdef Q_OS_MACOS
    macQueryVolume(std::move(callback));
#elif defined(Q_OS_WIN)
    const auto state = WindowsNative::queryVolume();
    callback(state.percent, state.muted, state.available);
#elif defined(Q_OS_LINUX)
    const QString wpctl = QStandardPaths::findExecutable(QStringLiteral("wpctl"));
    if (!wpctl.isEmpty()) {
        Detail::runHelper(wpctl, {QStringLiteral("get-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@")},
                          [callback](ProcessResult result) {
            const QRegularExpression re(QStringLiteral("^Volume:\\s+([0-9]+(?:\\.[0-9]+)?)(?:\\s+(\\[MUTED\\]))?\\s*$"));
            const auto match = re.match(QString::fromUtf8(result.output));
            bool valid = false;
            const double scalar = match.captured(1).toDouble(&valid);
            int percent = 50;
            valid = result.ok && match.hasMatch() && valid && Detail::percentFromScalar(scalar, &percent);
            callback(percent, !match.captured(2).isEmpty(), valid);
        });
        return;
    }
    const QString pactl = QStandardPaths::findExecutable(QStringLiteral("pactl"));
    if (!pactl.isEmpty()) {
        Detail::runHelper(pactl, {QStringLiteral("get-sink-volume"), QStringLiteral("@DEFAULT_SINK@")},
                          [pactl, callback](ProcessResult result) {
            const auto match = QRegularExpression(QStringLiteral("([0-9]+)%")).match(QString::fromUtf8(result.output));
            bool valid = false;
            const uint raw = match.captured(1).toUInt(&valid);
            if (!result.ok || !match.hasMatch() || !valid) { callback(50, false, false); return; }
            const int percent = int(qMin(raw, 100u));
            Detail::runHelper(pactl, {QStringLiteral("get-sink-mute"), QStringLiteral("@DEFAULT_SINK@")},
                              [percent, callback](ProcessResult mute) {
                const auto m = QRegularExpression(QStringLiteral("^Mute:\\s+(yes|no)\\s*$"))
                                   .match(QString::fromUtf8(mute.output));
                callback(percent, m.captured(1) == QLatin1String("yes"), mute.ok && m.hasMatch());
            });
        });
        return;
    }
    callback(50, false, false);
#else
    callback(50, false, false);
#endif
}

void setVolume(int percent)
{
    percent = qBound(0, percent, 100);
#ifdef Q_OS_MACOS
    macSetVolume(percent);
#elif defined(Q_OS_WIN)
    WindowsNative::setVolume(percent);
#elif defined(Q_OS_LINUX)
    if (auto queue = Detail::audioQueue())
        queue->append([percent](Detail::MutationQueue::Done done) { linuxWriteVolume(percent, done); }, true);
#endif
}

void toggleMute(std::function<void(int, bool, bool)> callback)
{
#ifdef Q_OS_MACOS
    macToggleMute(std::move(callback));
#elif defined(Q_OS_WIN)
    const auto state = WindowsNative::toggleMute();
    if (callback) callback(state.percent, state.muted, state.available);
#elif defined(Q_OS_LINUX)
    auto queue = Detail::audioQueue();
    if (!queue) { if (callback) callback(50, false, false); return; }
    queue->append([callback](Detail::MutationQueue::Done done) {
        const QString wpctl = QStandardPaths::findExecutable(QStringLiteral("wpctl"));
        const QString program = wpctl.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("pactl")) : wpctl;
        if (program.isEmpty()) { done(); if (callback) callback(50, false, false); return; }
        const QString command = wpctl.isEmpty() ? QStringLiteral("set-sink-mute") : QStringLiteral("set-mute");
        const QString sink = wpctl.isEmpty() ? QStringLiteral("@DEFAULT_SINK@") : QStringLiteral("@DEFAULT_AUDIO_SINK@");
        Detail::runHelper(program, {command, sink, QStringLiteral("toggle")}, [done, callback](ProcessResult result) {
            if (!result.ok) { done(); if (callback) callback(50, false, false); return; }
            queryVolume([done, callback](int percent, bool muted, bool ok) {
                done();
                if (callback) callback(percent, muted, ok);
            });
        });
    });
#else
    if (callback) callback(50, false, false);
#endif
}

void queryBrightness(std::function<void(int, bool)> callback)
{
    if (!callback) return;
#ifdef Q_OS_MACOS
    macQueryBrightness(std::move(callback));
#elif defined(Q_OS_LINUX)
    brightnessCall(QStringLiteral("brightnessMax"), [callback](int max, bool valid) {
        if (!valid || max <= 0) { callback(50, false); return; }
        brightnessCall(QStringLiteral("brightness"), [max, callback](int current, bool ok) {
            if (!ok || current > max) { callback(50, false); return; }
            callback(qRound(current * 100.0 / max), true);
        });
    });
#else
    callback(50, false);
#endif
}

void setBrightness(int percent)
{
    percent = qBound(0, percent, 100);
#ifdef Q_OS_MACOS
    macSetBrightness(percent);
#elif defined(Q_OS_LINUX)
    static QPointer<Detail::MutationQueue> queue;
    if (!queue && QCoreApplication::instance()) queue = new Detail::MutationQueue(QCoreApplication::instance());
    if (!queue) return;
    queue->append([percent](Detail::MutationQueue::Done done) {
        brightnessCall(QStringLiteral("brightnessMax"), [percent, done](int max, bool valid) {
            if (!valid || max <= 0) { done(); return; }
            auto msg = brightnessMessage(QStringLiteral("setBrightness"));
            msg.setArguments({qRound(double(percent) * max / 100.0)});
            auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 300),
                                                      QCoreApplication::instance());
            QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                             [done](QDBusPendingCallWatcher *finished) {
                finished->deleteLater();
                done();
            });
        });
    }, true);
#else
    Q_UNUSED(percent);
#endif
}
} // namespace DesktopActions
