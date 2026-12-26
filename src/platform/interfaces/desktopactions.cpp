#include "desktopactions.h"
#include "desktopactions_helpers.h"
#ifdef Q_OS_WIN
#include "windowsnative.h"
#endif

#include <QGuiApplication>
#include <QProcess>
#include <QStandardPaths>

#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#endif

namespace DesktopActions {

#ifdef Q_OS_WIN
namespace {
Outcome windowsAction(WindowsNative::Action action, const QString &label)
{
    const auto result = WindowsNative::sendAction(action);
    switch (result) {
    case WindowsNative::InputResult::Sent: return {true, label + QStringLiteral("：已请求")};
    case WindowsNative::InputResult::InvalidTarget: return {false, QStringLiteral("请先选择目标窗口")};
    case WindowsNative::InputResult::KeysHeld: return {false, QStringLiteral("请松开快捷键后重试")};
    case WindowsNative::InputResult::Partial: return {false, label + QStringLiteral("：按键未完整发送")};
    case WindowsNative::InputResult::Rejected:
        return {false, label + QStringLiteral("：系统拒绝发送按键（目标可能以管理员运行）")};
    }
    return {false, label};
}
}
#endif

#ifdef Q_OS_MACOS
Outcome macSendKeyChord(int virtualKey, bool cmd, bool ctrl, bool alt, bool shift, const QString &label);
Outcome macShowOverview();
Outcome macShowDesktop();
Outcome macSwitchInputMethod();
Outcome macToggleVirtualKeyboard();
bool macAccessibilityTrusted(bool promptUser);
#endif

#ifdef Q_OS_LINUX
namespace {

void requestKWinShortcut(QStringList candidates, std::function<void()> unavailable)
{
    const QString shortcut = candidates.takeFirst();
    auto msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.kglobalaccel"), QStringLiteral("/component/kwin"),
        QStringLiteral("org.kde.kglobalaccel.Component"), QStringLiteral("invokeShortcut"));
    msg.setArguments({shortcut});
    auto watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(msg, 600), QCoreApplication::instance());
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                     [candidates, unavailable](QDBusPendingCallWatcher *done) {
        const QDBusMessage reply = done->reply();
        done->deleteLater();
        if (reply.type() != QDBusMessage::ErrorMessage) return;
        // Retry aliases only after a definitive method/argument rejection.
        const QString error = reply.errorName();
        if (!candidates.isEmpty() &&
            (error == QLatin1String("org.freedesktop.DBus.Error.UnknownMethod") ||
             error == QLatin1String("org.freedesktop.DBus.Error.InvalidArgs"))) {
            requestKWinShortcut(candidates, unavailable);
            return;
        }
        if (Detail::definitelyRejectedDbusCall(error) && unavailable) { unavailable(); return; }
        showToast(QStringLiteral("桌面操作未确认完成"));
    });
}

bool invokeKWinShortcut(const QStringList &candidates, std::function<void()> unavailable = {})
{
    if (!QCoreApplication::instance() || !QDBusConnection::sessionBus().isConnected()) return false;
    requestKWinShortcut(candidates, unavailable);
    return true; // Submitted; a timeout never authorizes a second foreground action.
}

Outcome linuxSendShortcut(const QString &wtypeMod, const QString &wtypeKey,
                          const QString &xdotoolChord, const QString &label)
{
    const bool wayland = QGuiApplication::platformName().startsWith(QStringLiteral("wayland"));
    if (wayland) {
        const QString wtype = QStandardPaths::findExecutable(QStringLiteral("wtype"));
        if (!wtype.isEmpty()) {
            QStringList args;
            if (!wtypeMod.isEmpty()) args << QStringLiteral("-M") << wtypeMod;
            args << QStringLiteral("-k") << wtypeKey;
            if (!wtypeMod.isEmpty()) args << QStringLiteral("-m") << wtypeMod;
            Detail::runHelper(wtype, args, [label](Detail::ProcessResult result) {
                if (!result.ok) showToast(label + QStringLiteral("：按键发送失败"));
            });
            return {true, label + QStringLiteral("：已请求")};
        }
    }
    const QString xdotool = QStandardPaths::findExecutable(QStringLiteral("xdotool"));
    if (!xdotool.isEmpty() && !wayland) {
        Detail::runHelper(xdotool, {QStringLiteral("key"), QStringLiteral("--clearmodifiers"), xdotoolChord},
                          [label](Detail::ProcessResult result) {
            if (!result.ok) showToast(label + QStringLiteral("：按键发送失败"));
        });
        return {true, label + QStringLiteral("：已请求")};
    }
    return {false, label + QStringLiteral("：当前桌面缺少虚拟按键工具（可装 wtype）")};
}

} // namespace
#endif

bool accessibilityTrusted(bool promptUser)
{
#ifdef Q_OS_MACOS
    return macAccessibilityTrusted(promptUser);
#else
    Q_UNUSED(promptUser);
    return true;
#endif
}

Outcome navigateBack()
{
#ifdef Q_OS_MACOS
    // kVK_ANSI_LeftBracket = 0x21 -> Cmd + [
    return macSendKeyChord(0x21, true, false, false, false, QStringLiteral("返回上一页"));
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::Back, QStringLiteral("返回上一页"));
#elif defined(Q_OS_LINUX)
    return linuxSendShortcut(QStringLiteral("alt"), QStringLiteral("Left"),
                             QStringLiteral("Alt+Left"), QStringLiteral("返回上一页"));
#else
    return {false, QStringLiteral("当前平台暂未接入全局返回")};
#endif
}

Outcome navigateForward()
{
#ifdef Q_OS_MACOS
    // kVK_ANSI_RightBracket = 0x1E -> Cmd + ]
    return macSendKeyChord(0x1E, true, false, false, false, QStringLiteral("前进下一页"));
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::Forward, QStringLiteral("前进下一页"));
#elif defined(Q_OS_LINUX)
    return linuxSendShortcut(QStringLiteral("alt"), QStringLiteral("Right"),
                             QStringLiteral("Alt+Right"), QStringLiteral("前进下一页"));
#else
    return {false, QStringLiteral("当前平台暂未接入全局前进")};
#endif
}

Outcome showOverview()
{
#ifdef Q_OS_MACOS
    return macShowOverview();
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::Overview, QStringLiteral("展开任务视图"));
#elif defined(Q_OS_LINUX)
    if (invokeKWinShortcut({QStringLiteral("Overview"),
                            QStringLiteral("ExposeAll"),
                            QStringLiteral("ShowDesktopGrid")})) {
        return {true, QStringLiteral("已请求展开多任务全览")};
    }
    return {false, QStringLiteral("无法唤起桌面全览（需 KDE KWin Overview）")};
#else
    return {false, QStringLiteral("当前平台暂未接入多任务全览")};
#endif
}

Outcome showDesktop()
{
#ifdef Q_OS_MACOS
    return macShowDesktop();
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::Desktop, QStringLiteral("显示桌面"));
#elif defined(Q_OS_LINUX)
    if (invokeKWinShortcut({QStringLiteral("Show Desktop")})) {
        return {true, QStringLiteral("已请求显示桌面")};
    }
    return {false, QStringLiteral("无法切换显示桌面")};
#else
    return {false, QStringLiteral("当前平台暂未接入显示桌面")};
#endif
}

Outcome nextTab()
{
#ifdef Q_OS_MACOS
    // kVK_Tab = 0x30 -> Ctrl + Tab
    return macSendKeyChord(0x30, false, true, false, false, QStringLiteral("切换下一个标签"));
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::NextTab, QStringLiteral("切换下一个标签"));
#elif defined(Q_OS_LINUX)
    return linuxSendShortcut(QStringLiteral("ctrl"), QStringLiteral("Tab"),
                             QStringLiteral("ctrl+Tab"), QStringLiteral("切换下一个标签"));
#else
    return {false, QStringLiteral("当前平台暂未接入标签切换")};
#endif
}

Outcome closeActiveWindow()
{
#ifdef Q_OS_MACOS
    // kVK_ANSI_W = 0x0D -> Cmd + W
    return macSendKeyChord(0x0D, true, false, false, false, QStringLiteral("关闭当前标签 / 窗口"));
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::Close, QStringLiteral("关闭当前窗口"));
#elif defined(Q_OS_LINUX)
    if (invokeKWinShortcut({QStringLiteral("Window Close")}, [] {
            const auto outcome = linuxSendShortcut(QStringLiteral("ctrl"), QStringLiteral("w"),
                                                    QStringLiteral("ctrl+w"), QStringLiteral("关闭当前标签"));
            if (!outcome.ok) showToast(outcome.message);
        })) {
        return {true, QStringLiteral("已请求关闭当前窗口")};
    }
    return linuxSendShortcut(QStringLiteral("ctrl"), QStringLiteral("w"),
                             QStringLiteral("ctrl+w"), QStringLiteral("关闭当前标签"));
#else
    return {false, QStringLiteral("当前平台暂未接入窗口关闭")};
#endif
}

Outcome minimizeActiveWindow()
{
#ifdef Q_OS_MACOS
    // kVK_ANSI_M = 0x2E -> Cmd + M
    return macSendKeyChord(0x2E, true, false, false, false, QStringLiteral("最小化当前窗口"));
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::Minimize, QStringLiteral("最小化当前窗口"));
#elif defined(Q_OS_LINUX)
    if (invokeKWinShortcut({QStringLiteral("Window Minimize")})) {
        return {true, QStringLiteral("已请求最小化当前窗口")};
    }
    return {false, QStringLiteral("无法最小化当前窗口")};
#else
    return {false, QStringLiteral("当前平台暂未接入窗口最小化")};
#endif
}

Outcome toggleFullscreenActiveWindow()
{
#ifdef Q_OS_MACOS
    // kVK_ANSI_F = 0x03 -> Ctrl + Cmd + F
    return macSendKeyChord(0x03, true, true, false, false, QStringLiteral("切换全屏窗口"));
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::ToggleMaximize, QStringLiteral("切换窗口最大化"));
#elif defined(Q_OS_LINUX)
    if (invokeKWinShortcut({QStringLiteral("Window Maximize"), QStringLiteral("Window Fullscreen")})) {
        return {true, QStringLiteral("已请求切换窗口最大化")};
    }
    return {false, QStringLiteral("无法切换窗口最大化")};
#else
    return {false, QStringLiteral("当前平台暂未接入全屏切换")};
#endif
}

Outcome copySelection()
{
#ifdef Q_OS_MACOS
    // kVK_ANSI_C = 0x08 -> Cmd + C
    return macSendKeyChord(0x08, true, false, false, false, QStringLiteral("复制所选内容"));
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::Copy, QStringLiteral("复制所选内容"));
#elif defined(Q_OS_LINUX)
    return linuxSendShortcut(QStringLiteral("ctrl"), QStringLiteral("c"),
                             QStringLiteral("ctrl+c"), QStringLiteral("复制所选内容"));
#else
    return {false, QStringLiteral("当前平台暂未接入自动复制")};
#endif
}

Outcome pasteClipboard()
{
#ifdef Q_OS_MACOS
    // kVK_ANSI_V = 0x09 -> Cmd + V
    return macSendKeyChord(0x09, true, false, false, false, QStringLiteral("已粘贴到当前窗口"));
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::Paste, QStringLiteral("粘贴到当前窗口"));
#elif defined(Q_OS_LINUX)
    return linuxSendShortcut(QStringLiteral("ctrl"), QStringLiteral("v"),
                             QStringLiteral("ctrl+v"), QStringLiteral("已粘贴到当前窗口"));
#else
    return {false, QStringLiteral("已复制到剪贴板，请按 Ctrl+V 粘贴")};
#endif
}

Outcome switchInputMethod()
{
#ifdef Q_OS_MACOS
    return macSwitchInputMethod();
#elif defined(Q_OS_WIN)
    return windowsAction(WindowsNative::Action::SwitchInput, QStringLiteral("切换输入法"));
#elif defined(Q_OS_LINUX)
    const QString fcitx = QStandardPaths::findExecutable(QStringLiteral("fcitx5-remote"));
    if (!fcitx.isEmpty() && QProcess::startDetached(fcitx, {QStringLiteral("-t")})) {
        return {true, QStringLiteral("✓ 已切换输入法")};
    }
    return linuxSendShortcut(QStringLiteral("ctrl"), QStringLiteral("space"),
                             QStringLiteral("ctrl+space"), QStringLiteral("切换输入法"));
#else
    return {false, QStringLiteral("当前平台暂未接入输入法切换")};
#endif
}

Outcome toggleVirtualKeyboard()
{
#ifdef Q_OS_MACOS
    return macToggleVirtualKeyboard();
#elif defined(Q_OS_WIN)
    if (WindowsNative::toggleTouchKeyboard())
        return {true, QStringLiteral("✓ 已切换触控键盘")};
    return windowsAction(WindowsNative::Action::VirtualKeyboard, QStringLiteral("切换屏幕键盘"));
#elif defined(Q_OS_LINUX)
    for (const QString &candidate : {QStringLiteral("qtvirtualkeyboard"), QStringLiteral("onboard"), QStringLiteral("maliit-keyboard")}) {
        const QString exe = QStandardPaths::findExecutable(candidate);
        if (!exe.isEmpty() && launchDetachedApp(exe, {}, candidate))
            return {true, QStringLiteral("✓ 已唤起屏幕键盘")};
    }
    return {false, QStringLiteral("未检测到已安装的屏幕软键盘")};
#else
    return {false, QStringLiteral("当前平台暂未接入屏幕键盘")};
#endif
}

} // namespace DesktopActions
