#include "desktopactions.h"

#include <QApplication>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <utility>

#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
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

class SafeProcess final : public QProcess {
public:
    using QProcess::QProcess;
    ~SafeProcess() override
    {
        if (state() != QProcess::NotRunning) {
            kill();
            waitForFinished(300);
        }
    }
};

} // namespace
#endif

void queryVolume(std::function<void(int, bool, bool)> callback)
{
    if (!callback) return;
#ifdef Q_OS_MACOS
    macQueryVolume(std::move(callback));
#elif defined(Q_OS_LINUX)
    const QString wpctl = QStandardPaths::findExecutable(QStringLiteral("wpctl"));
    if (!wpctl.isEmpty()) {
        auto proc = new SafeProcess(qApp);
        QObject::connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), qApp,
                         [proc, callback](int code, QProcess::ExitStatus status) {
            const QString out = QString::fromUtf8(proc->readAllStandardOutput());
            proc->deleteLater();
            if (status != QProcess::NormalExit || code != 0) {
                callback(50, false, false);
                return;
            }
            // Output format: "Volume: 0.65" or "Volume: 0.65 [MUTED]"
            const QRegularExpression re(QStringLiteral("([0-9]+\\.[0-9]+)"));
            const auto match = re.match(out);
            const int vol = match.hasMatch() ? qBound(0, qRound(match.captured(1).toDouble() * 100.0), 100) : 50;
            callback(vol, out.contains(QStringLiteral("MUTED")), true);
        });
        proc->start(wpctl, {QStringLiteral("get-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@")});
        return;
    }
    const QString pactl = QStandardPaths::findExecutable(QStringLiteral("pactl"));
    if (!pactl.isEmpty()) {
        auto proc = new QProcess(qApp);
        QObject::connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), qApp,
                         [proc, callback](int code, QProcess::ExitStatus status) {
            const QString out = QString::fromUtf8(proc->readAllStandardOutput());
            proc->deleteLater();
            if (status != QProcess::NormalExit || code != 0) {
                callback(50, false, false);
                return;
            }
            const QRegularExpression re(QStringLiteral("([0-9]+)%"));
            const auto match = re.match(out);
            const int vol = match.hasMatch() ? qBound(0, match.captured(1).toInt(), 100) : 50;
            callback(vol, false, true);
        });
        proc->start(pactl, {QStringLiteral("get-sink-volume"), QStringLiteral("@DEFAULT_SINK@")});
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
#elif defined(Q_OS_LINUX)
    const QString wpctl = QStandardPaths::findExecutable(QStringLiteral("wpctl"));
    if (!wpctl.isEmpty()) {
        QProcess::startDetached(wpctl, {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("0")});
        QProcess::startDetached(wpctl, {QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("%1%").arg(percent)});
        return;
    }
    const QString pactl = QStandardPaths::findExecutable(QStringLiteral("pactl"));
    if (!pactl.isEmpty()) {
        QProcess::startDetached(pactl, {QStringLiteral("set-sink-mute"), QStringLiteral("@DEFAULT_SINK@"), QStringLiteral("0")});
        QProcess::startDetached(pactl, {QStringLiteral("set-sink-volume"), QStringLiteral("@DEFAULT_SINK@"), QStringLiteral("%1%").arg(percent)});
    }
#endif
}

void toggleMute(std::function<void(int, bool, bool)> callback)
{
#ifdef Q_OS_MACOS
    macToggleMute(std::move(callback));
#elif defined(Q_OS_LINUX)
    const QString wpctl = QStandardPaths::findExecutable(QStringLiteral("wpctl"));
    if (!wpctl.isEmpty()) {
        auto proc = new SafeProcess(qApp);
        QObject::connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), qApp,
                         [proc, callback](int, QProcess::ExitStatus) {
            proc->deleteLater();
            if (callback) queryVolume(callback);
        });
        proc->start(wpctl, {QStringLiteral("set-mute"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("toggle")});
        return;
    }
    if (callback) callback(50, false, false);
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
    auto session = QDBusConnection::sessionBus();
    auto maxMsg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.Solid.PowerManagement"),
        QStringLiteral("/org/kde/Solid/PowerManagement/Actions/BrightnessControl"),
        QStringLiteral("org.kde.Solid.PowerManagement.Actions.BrightnessControl"),
        QStringLiteral("brightnessMax"));
    const QDBusMessage maxReply = session.call(maxMsg, QDBus::Block, 300);
    if (maxReply.type() == QDBusMessage::ReplyMessage && !maxReply.arguments().isEmpty()) {
        const int maxVal = maxReply.arguments().first().toInt();
        if (maxVal > 0) {
            auto curMsg = QDBusMessage::createMethodCall(
                QStringLiteral("org.kde.Solid.PowerManagement"),
                QStringLiteral("/org/kde/Solid/PowerManagement/Actions/BrightnessControl"),
                QStringLiteral("org.kde.Solid.PowerManagement.Actions.BrightnessControl"),
                QStringLiteral("brightness"));
            const QDBusMessage curReply = session.call(curMsg, QDBus::Block, 300);
            if (curReply.type() == QDBusMessage::ReplyMessage && !curReply.arguments().isEmpty()) {
                const int cur = curReply.arguments().first().toInt();
                callback(qBound(0, qRound(cur * 100.0 / maxVal), 100), true);
                return;
            }
        }
    }
    callback(50, false);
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
    auto session = QDBusConnection::sessionBus();
    auto maxMsg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.Solid.PowerManagement"),
        QStringLiteral("/org/kde/Solid/PowerManagement/Actions/BrightnessControl"),
        QStringLiteral("org.kde.Solid.PowerManagement.Actions.BrightnessControl"),
        QStringLiteral("brightnessMax"));
    const QDBusMessage maxReply = session.call(maxMsg, QDBus::Block, 300);
    if (maxReply.type() == QDBusMessage::ReplyMessage && !maxReply.arguments().isEmpty()) {
        const int maxVal = maxReply.arguments().first().toInt();
        if (maxVal > 0) {
            auto setMsg = QDBusMessage::createMethodCall(
                QStringLiteral("org.kde.Solid.PowerManagement"),
                QStringLiteral("/org/kde/Solid/PowerManagement/Actions/BrightnessControl"),
                QStringLiteral("org.kde.Solid.PowerManagement.Actions.BrightnessControl"),
                QStringLiteral("setBrightness"));
            setMsg.setArguments({qRound(percent * maxVal / 100.0)});
            session.asyncCall(setMsg);
        }
    }
#else
    Q_UNUSED(percent);
#endif
}

} // namespace DesktopActions
