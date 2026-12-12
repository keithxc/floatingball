#include "desktopactions.h"
#include "desktopactions_helpers.h"
#include "desktop_hardware_policy_p.h"
#ifdef Q_OS_WIN
#include "windowsnative.h"
#endif

#include <QRegularExpression>
#include <QStandardPaths>
#include <utility>

namespace DesktopActions {
namespace {
struct TestAudioState {
    int percent = 0;
    bool muted = true;
};

TestAudioState &testAudioState()
{
    static TestAudioState state;
    return state;
}
} // namespace

#ifdef Q_OS_MACOS
void macQueryVolume(std::function<void(int, bool, bool)> callback);
void macSetVolume(int percent);
void macToggleMute(std::function<void(int, bool, bool)> callback);
#endif

#ifdef Q_OS_LINUX
namespace {
using Detail::ProcessResult;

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
    if (Detail::isHardwareTestMode()) {
        const auto &state = testAudioState();
        callback(state.percent, state.muted, true);
        return;
    }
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
    if (Detail::isHardwareTestMode()) {
        auto &state = testAudioState();
        state.percent = percent;
        if (percent > 0) state.muted = false;
        return;
    }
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
    if (Detail::isHardwareTestMode()) {
        auto &state = testAudioState();
        state.muted = !state.muted;
        if (callback) callback(state.percent, state.muted, true);
        return;
    }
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

} // namespace DesktopActions
