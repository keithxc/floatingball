#include "desktopactions.h"
#include "capturecommands.h"
#include "desktopactions_helpers.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#ifdef Q_OS_WIN
#include "windowsnative.h"
#include <qt_windows.h>
#include <shlobj.h>
#endif

namespace DesktopActions {

#ifdef Q_OS_MACOS
Outcome macTriggerNativeScreenshot();
Outcome macTriggerNativeScreenRecord();
Outcome macTriggerNativeScrollCapture();
#endif

#ifdef Q_OS_LINUX
namespace {

QString sanitizeSystemdUnitSlug(const QString &raw)
{
    QString slug;
    slug.reserve(36);
    bool lastDash = false;
    for (const QChar ch : raw) {
        if (slug.size() >= 36) break;
        const QChar lower = ch.toLower();
        if ((lower >= QLatin1Char('a') && lower <= QLatin1Char('z')) ||
            (lower >= QLatin1Char('0') && lower <= QLatin1Char('9')) ||
            lower == QLatin1Char('_')) {
            slug.append(lower);
            lastDash = false;
        } else if (!slug.isEmpty() && !lastDash) {
            slug.append(QLatin1Char('-'));
            lastDash = true;
        }
    }
    while (slug.endsWith(QLatin1Char('-'))) slug.chop(1);
    return slug.isEmpty() ? QStringLiteral("app") : slug;
}

bool openUrlIsolated(const QUrl &url, const QString &hint)
{
    const QString urlStr = url.toString();
    if (!urlStr.isEmpty()) {
        const QString kio = QStandardPaths::findExecutable(QStringLiteral("kioclient"));
        if (!kio.isEmpty() && launchDetachedApp(kio, {QStringLiteral("exec"), urlStr}, hint)) {
            return true;
        }
        const QString xdg = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
        if (!xdg.isEmpty() && launchDetachedApp(xdg, {urlStr}, hint)) {
            return true;
        }
    }
    return QDesktopServices::openUrl(url);
}

} // namespace
#endif

#ifdef Q_OS_LINUX
QStringList buildSystemdLaunchArgs(const QString &program,
                                   const QStringList &arguments,
                                   const QString &appIdHint,
                                   const QString &workingDir,
                                   const QString &uniqueSuffix)
{
    const QString hintSource = !appIdHint.trimmed().isEmpty()
        ? appIdHint.trimmed()
        : QFileInfo(program).completeBaseName();
    const QString slug = sanitizeSystemdUnitSlug(hintSource);
    const QString suffix = !uniqueSuffix.trimmed().isEmpty()
        ? sanitizeSystemdUnitSlug(uniqueSuffix.trimmed())
        : QUuid::createUuid().toString(QUuid::Id128).left(8);

    QStringList args{
        QStringLiteral("--user"),
        QStringLiteral("--collect"),
        QStringLiteral("--service-type=exec"),
        QStringLiteral("--quiet"),
        QStringLiteral("--slice=app.slice"),
        QStringLiteral("-p"),
        QStringLiteral("ExitType=cgroup"),
        QStringLiteral("--unit=app-floatingball-%1-%2.service").arg(slug, suffix),
    };

    QString effectiveDir = workingDir.trimmed();
    if (effectiveDir.isEmpty() || !QDir(effectiveDir).exists()) {
        effectiveDir = QDir::homePath();
    }
    if (!effectiveDir.isEmpty() && QDir(effectiveDir).exists()) {
        args << (QStringLiteral("--working-directory=") + effectiveDir);
    }

    args << QStringLiteral("--") << program;
    args.append(arguments);
    return args;
}
#endif

bool launchDetachedApp(const QString &program,
                       const QStringList &arguments,
                       const QString &appIdHint,
                       const QString &workingDir)
{
    const QString prog = program.trimmed();
    if (prog.isEmpty()) return false;

    QString effectiveDir = workingDir.trimmed();
    if (effectiveDir.isEmpty() || !QDir(effectiveDir).exists()) {
        effectiveDir = QDir::homePath();
    }

#ifdef Q_OS_LINUX
    const QString systemdRun = QStandardPaths::findExecutable(QStringLiteral("systemd-run"));
    if (!systemdRun.isEmpty() && !qEnvironmentVariableIsSet("FLOATINGBALL_DISABLE_SYSTEMD_RUN") &&
        !Detail::needsLiteralExec(prog, arguments) && QCoreApplication::instance()) {
        // Once the client starts, any lost reply has an unknown manager outcome.
        // Never launch a second copy in that case. bool reports request submission.
        Detail::runHelper(systemdRun, buildSystemdLaunchArgs(prog, arguments, appIdHint, effectiveDir),
                          [prog, arguments, effectiveDir](Detail::ProcessResult result) {
            if (result.failedToStart) {
                if (QProcess::startDetached(prog, arguments, effectiveDir)) return;
            } else if (result.ok) {
                return;
            }
            showToast(QStringLiteral("无法确认应用启动，请检查目标应用"));
        }, 10000);
        return true;
    }
#else
    Q_UNUSED(appIdHint);
#endif
    return QProcess::startDetached(prog, arguments, effectiveDir);
}

Outcome openTerminal()
{
#ifdef Q_OS_MACOS
    if (QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-a"), QStringLiteral("Terminal")}))
        return {true, QStringLiteral("✓ 已打开终端")};
#elif defined(Q_OS_WIN)
    for (const QString &candidate : {QStringLiteral("wt.exe"), QStringLiteral("pwsh.exe"), QStringLiteral("powershell.exe")}) {
        const QString exe = QStandardPaths::findExecutable(candidate);
        if (!exe.isEmpty() && QProcess::startDetached(exe, {}))
            return {true, QStringLiteral("✓ 已打开终端")};
    }
    wchar_t systemDir[MAX_PATH + 1] = {};
    const UINT length = GetSystemDirectoryW(systemDir, MAX_PATH + 1);
    if (length > 0 && length <= MAX_PATH &&
        QProcess::startDetached(QString::fromWCharArray(systemDir, int(length)) + QStringLiteral("/cmd.exe"), {}))
        return {true, QStringLiteral("✓ 已打开终端")};
#else
    for (const QString &candidate : {QStringLiteral("konsole"), QStringLiteral("kitty"),
                                     QStringLiteral("alacritty"), QStringLiteral("gnome-terminal"),
                                     QStringLiteral("x-terminal-emulator"), QStringLiteral("xterm")}) {
        const QString exe = QStandardPaths::findExecutable(candidate);
        if (!exe.isEmpty() && launchDetachedApp(exe, {}, candidate))
            return {true, QStringLiteral("✓ 已打开终端")};
    }
#endif
    return {false, QStringLiteral("没有找到可用的终端程序")};
}

Outcome openBrowser()
{
    const QUrl url(QStringLiteral("https://www.google.com"));
#ifdef Q_OS_LINUX
    if (openUrlIsolated(url, QStringLiteral("browser")))
#else
    if (QDesktopServices::openUrl(url))
#endif
        return {true, QStringLiteral("✓ 已打开默认浏览器")};
    return {false, QStringLiteral("无法打开默认浏览器")};
}

Outcome openHomeFolder()
{
    const QString home = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    const QUrl url = QUrl::fromLocalFile(home);
#ifdef Q_OS_LINUX
    if (openUrlIsolated(url, QStringLiteral("folder-home")))
#else
    if (QDesktopServices::openUrl(url))
#endif
        return {true, QStringLiteral("✓ 已打开主目录")};
    return {false, QStringLiteral("无法打开主目录")};
}

Outcome openDownloadsFolder()
{
    QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (downloads.isEmpty())
        downloads = QDir::homePath() + QStringLiteral("/Downloads");
    const QUrl url = QUrl::fromLocalFile(downloads);
#ifdef Q_OS_LINUX
    if (openUrlIsolated(url, QStringLiteral("folder-downloads")))
#else
    if (QDesktopServices::openUrl(url))
#endif
        return {true, QStringLiteral("✓ 已打开下载目录")};
    return {false, QStringLiteral("无法打开下载目录")};
}

Outcome openTrash()
{
#ifdef Q_OS_MACOS
    if (QProcess::startDetached(
            QStringLiteral("/usr/bin/osascript"),
            {QStringLiteral("-e"), QStringLiteral("tell application \"Finder\" to open trash"),
             QStringLiteral("-e"), QStringLiteral("tell application \"Finder\" to activate")})) {
        return {true, QStringLiteral("✓ 已打开废纸篓")};
    }
    if (QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QDir::homePath() + QStringLiteral("/.Trash")}))
        return {true, QStringLiteral("✓ 已打开废纸篓")};
    return {false, QStringLiteral("无法打开废纸篓")};
#elif defined(Q_OS_WIN)
    PIDLIST_ABSOLUTE folder = nullptr;
    const HRESULT result = SHGetKnownFolderIDList(FOLDERID_RecycleBinFolder, 0, nullptr, &folder);
    const HRESULT opened = SUCCEEDED(result) ? SHOpenFolderAndSelectItems(folder, 0, nullptr, 0) : result;
    CoTaskMemFree(folder);
    if (SUCCEEDED(opened))
        return {true, QStringLiteral("✓ 已打开回收站")};
    return {false, QStringLiteral("无法打开回收站")};
#elif defined(Q_OS_LINUX)
    if (openUrlIsolated(QUrl(QStringLiteral("trash:///")), QStringLiteral("trash")))
        return {true, QStringLiteral("✓ 已打开回收站")};
    return {false, QStringLiteral("无法打开回收站")};
#else
    if (QDesktopServices::openUrl(QUrl(QStringLiteral("trash:///"))))
        return {true, QStringLiteral("✓ 已打开回收站")};
    return {false, QStringLiteral("无法打开回收站")};
#endif
}

namespace {
Outcome nativeCaptureDefault(CaptureCommands::Action action)
{
#ifdef Q_OS_MACOS
    return action == CaptureCommands::Action::Recording
        ? macTriggerNativeScreenRecord() : macTriggerNativeScreenshot();
#else
    CaptureCommands::NativeBridge bridge;
#ifdef Q_OS_LINUX
    bridge.platform = CaptureCommands::Platform::Linux;
#elif defined(Q_OS_WIN)
    if (action == CaptureCommands::Action::Recording) {
        const bool ok = WindowsNative::triggerScreenRecordChord();
        return {ok, ok ? QStringLiteral("✓ 已启动 Windows 录屏") : QStringLiteral("无法启动 Windows 录屏")};
    }
    bridge.platform = CaptureCommands::Platform::Windows;
#endif
    bridge.findExecutable = [](const QString &name) { return QStandardPaths::findExecutable(name); };
    bridge.launch = [](const QString &path, const QStringList &args) {
        return launchDetachedApp(path, args, QFileInfo(path).completeBaseName());
    };
    bridge.openUrl = [](const QString &url) { return QDesktopServices::openUrl(QUrl(url)); };
    return CaptureCommands::runNative(action, bridge);
#endif
}

Outcome captureWithOverride(CaptureCommands::Action action)
{
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "FloatingBall", "FloatingBall");
    return CaptureCommands::run(action, settings,
        [](const QString &program, const QStringList &arguments) {
            // Direct argv avoids shell and systemd expansion of literal user arguments.
            return QProcess::startDetached(program, arguments);
        }, [action] { return nativeCaptureDefault(action); });
}
} // namespace

Outcome triggerNativeScreenshot()
{
    return captureWithOverride(CaptureCommands::Action::Screenshot);
}

Outcome triggerNativeScreenRecord()
{
    return captureWithOverride(CaptureCommands::Action::Recording);
}

Outcome triggerNativeScrollCapture()
{
#ifdef Q_OS_MACOS
    return macTriggerNativeScrollCapture();
#else
    return nativeCaptureDefault(CaptureCommands::Action::Screenshot);
#endif
}

} // namespace DesktopActions
