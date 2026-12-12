#include "touch-ux-test-support.h"

#ifdef Q_OS_LINUX

#include "appdock_kwin_script_p.h"
#include "desktopactions.h"
#include "floatingball.h"
#include "floatingwindow.h"
#include "systempopover.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QTemporaryDir>

namespace TouchUxTest {
void runLinuxIntegrationSuite(FloatingBall &ball, const QTemporaryDir &temp)
{
    check(AppDockKWin::authenticatedPublisher(QStringLiteral(":1.12"), QStringLiteral(":1.12")) &&
              !AppDockKWin::authenticatedPublisher(QStringLiteral(":1.12"), QStringLiteral(":1.45")) &&
              !AppDockKWin::authenticatedPublisher(QString(), QString()),
          "window bridge accepts only the compositor's bound unique bus identity");

    // ------------------------------------------------------------------------
    // 12. Linux Detached App Launch cgroup Isolation (systemd-run app.slice)
    // ------------------------------------------------------------------------
    {
        const QStringList args = DesktopActions::buildSystemdLaunchArgs(
            QStringLiteral("/usr/bin/google-chrome-stable"),
            {QStringLiteral("--new-window"), QStringLiteral("https://example.com")},
            QStringLiteral("Google Chrome.desktop"),
            temp.path(),
            QStringLiteral("ab12cd34"));
        check(args.contains(QStringLiteral("--user")) &&
                  args.contains(QStringLiteral("--collect")) &&
                  args.contains(QStringLiteral("--service-type=exec")) &&
                  !args.contains(QStringLiteral("--no-block")) &&
                  args.contains(QStringLiteral("--slice=app.slice")) &&
                  args.contains(QStringLiteral("ExitType=cgroup")) &&
                  args.contains(QStringLiteral("--unit=app-floatingball-google-chrome-desktop-ab12cd34.service")) &&
                  args.contains(QStringLiteral("--working-directory=") + temp.path()),
              "buildSystemdLaunchArgs builds isolated app.slice transient unit with ExitType=cgroup and sanitized unit name");
        const int sepIdx = args.indexOf(QStringLiteral("--"));
        check(sepIdx > 0 &&
                  sepIdx + 4 == args.size() &&
                  args[sepIdx + 1] == QStringLiteral("/usr/bin/google-chrome-stable") &&
                  args[sepIdx + 2] == QStringLiteral("--new-window") &&
                  args[sepIdx + 3] == QStringLiteral("https://example.com"),
              "buildSystemdLaunchArgs preserves program and arguments verbatim after -- separator");

        // Verify fallback still launches cleanly when systemd-run is disabled
        qputenv("FLOATINGBALL_DISABLE_SYSTEMD_RUN", "1");
        const QString marker = temp.path() + QStringLiteral("/fallback-launch.txt");
        check(DesktopActions::launchDetachedApp(
                  QStringLiteral("/bin/sh"),
                  {QStringLiteral("-c"), QStringLiteral("echo ok > \"$1\""), QStringLiteral("_"), marker},
                  QStringLiteral("fallback-probe"),
                  temp.path()),
              "launchDetachedApp falls back cleanly to QProcess::startDetached when systemd-run is disabled");
        qunsetenv("FLOATINGBALL_DISABLE_SYSTEMD_RUN");
        for (int i = 0; i < 20 && !QFileInfo::exists(marker); ++i) waitMs(25);
        check(QFileInfo::exists(marker), "fallback detached launch executed target command");
    }

    // ------------------------------------------------------------------------
    // 13. X11 _NET_WM_ICON decoding + VirtualBoxVM helper desktop/icon resolution
    // ------------------------------------------------------------------------
    {
        // 13a. EWMH _NET_WM_ICON multi-size ARGB32 decoder
        QList<quint32> cardinals;
        // 4x4 red icon
        cardinals << 4u << 4u;
        for (int i = 0; i < 16; ++i) cardinals << 0xFFE63946u;
        // 16x16 Windows-blue icon
        cardinals << 16u << 16u;
        for (int i = 0; i < 256; ++i) cardinals << 0xFF0078D7u;
        // Trailing truncated entry (must be ignored safely without losing valid sizes)
        cardinals << 64u << 64u << 0xFFFFFFFFu;

        const QIcon decoded = AppDockModel::decodeNetWmIcon(cardinals);
        check(!decoded.isNull(), "decodeNetWmIcon decodes valid multi-size EWMH ARGB32 icon payloads");
        const QImage decodedImg = decoded.pixmap(16, 16).toImage().convertToFormat(QImage::Format_ARGB32);
        check(decodedImg.width() == 16 && decodedImg.height() == 16 &&
                  decodedImg.pixelColor(8, 8) == QColor(0x00, 0x78, 0xD7, 0xFF),
              "decodeNetWmIcon preserves exact ARGB32 pixel colors and ignores trailing truncated frames");

        const QList<quint32> transparentOnly{2u, 2u, 0x00112233u, 0x00112233u, 0x00112233u, 0x00112233u};
        check(AppDockModel::decodeNetWmIcon(transparentOnly).isNull(),
              "decodeNetWmIcon rejects fully transparent frames");
        const QList<quint32> malformed{0u, 16u, 0xFFFFFFFFu};
        check(AppDockModel::decodeNetWmIcon(malformed).isNull(),
              "decodeNetWmIcon rejects zero-dimension icon headers");

        // 13b. VirtualBox Manager vs VirtualBoxVM (Windows VM) icon + desktop resolution
        const QString vboxDeskDir = temp.path() + QStringLiteral("/vbox-desktops");
        QDir().mkpath(vboxDeskDir);

        // Distinct green icon for virtualbox.desktop, orange icon for note.desktop
        const QString vboxPng = vboxDeskDir + QStringLiteral("/virtualbox-test.png");
        QImage vboxImg(32, 32, QImage::Format_ARGB32);
        vboxImg.fill(QColor(0x22, 0x99, 0x54, 0xFF));
        check(vboxImg.save(vboxPng), "saved synthetic VirtualBox desktop icon fixture");

        const QString notePng = vboxDeskDir + QStringLiteral("/note-test.png");
        QImage noteImg(32, 32, QImage::Format_ARGB32);
        noteImg.fill(QColor(0xE6, 0x7E, 0x22, 0xFF));
        check(noteImg.save(notePng), "saved synthetic Note desktop icon fixture");

        auto writeTextFile = [](const QString &path, const QString &text) {
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return false;
            f.write(text.toUtf8());
            return true;
        };
        check(writeTextFile(vboxDeskDir + QStringLiteral("/virtualbox.desktop"),
                            QStringLiteral("[Desktop Entry]\n"
                                           "Type=Application\n"
                                           "Name=Oracle VirtualBox\n"
                                           "Exec=VirtualBox %U\n"
                                           "Icon=%1\n"
                                           "StartupWMClass=VirtualBox Manager\n").arg(vboxPng)),
              "wrote virtualbox.desktop test fixture");
        check(writeTextFile(vboxDeskDir + QStringLiteral("/note.desktop"),
                            QStringLiteral("[Desktop Entry]\n"
                                           "Type=Application\n"
                                           "Name=Note\n"
                                           "Exec=note\n"
                                           "Icon=%1\n").arg(notePng)),
              "wrote note.desktop test fixture");

        ball.dockModel()->setDesktopSearchDirsForTest({vboxDeskDir});

        const QString payload = QStringLiteral(R"JSON({
            "activeFullscreen": false,
            "windows": [
                {
                    "id": "{mgr-1}",
                    "pid": 1631786,
                    "iconRev": 0,
                    "desktopFile": "VirtualBox",
                    "resourceClass": "VirtualBox Manager",
                    "caption": "Oracle VirtualBox Manager",
                    "active": false,
                    "minimized": false,
                    "demandsAttention": false
                },
                {
                    "id": "{vm-1}",
                    "pid": 1631884,
                    "iconRev": 0,
                    "desktopFile": "VirtualBoxVM",
                    "resourceClass": "VirtualBox Machine",
                    "caption": "win10_tiny [Running] - Oracle VirtualBox",
                    "active": true,
                    "minimized": false,
                    "demandsAttention": false
                },
                {
                    "id": "{notepad-1}",
                    "pid": 4242,
                    "iconRev": 0,
                    "desktopFile": "notepad",
                    "resourceClass": "notepad",
                    "caption": "Scratchpad",
                    "active": false,
                    "minimized": false,
                    "demandsAttention": false
                }
            ]
        })JSON");

        int x11Calls = 0;
        bool calledForManager = false;
        ball.dockModel()->setX11WindowIconProviderForTest(
            [&](quint32 pid, const QString &df, const QString &cls, const QString &) -> QIcon {
                ++x11Calls;
                if (pid == 1631786 || cls == QLatin1String("VirtualBox Manager")) {
                    calledForManager = true;
                }
                if (pid == 1631884 && df == QLatin1String("VirtualBoxVM") &&
                    cls == QLatin1String("VirtualBox Machine")) {
                    return decoded; // Windows-blue _NET_WM_ICON
                }
                return {};
            });

        ball.dockModel()->applyKWinWindowPayloadForTest(payload);
        auto findByWinId = [&](const QString &winId) -> DockAppEntry {
            for (const DockAppEntry &e : ball.dockModel()->openWindows()) {
                if (e.windowId == winId) return e;
            }
            return {};
        };

        const DockAppEntry mgr = findByWinId(QStringLiteral("{mgr-1}"));
        const DockAppEntry vm = findByWinId(QStringLiteral("{vm-1}"));
        const DockAppEntry notepad = findByWinId(QStringLiteral("{notepad-1}"));

        const QColor mgrCenter = mgr.icon.pixmap(32, 32).toImage().convertToFormat(QImage::Format_ARGB32).pixelColor(16, 16);
        const QColor vmCenter = vm.icon.pixmap(16, 16).toImage().convertToFormat(QImage::Format_ARGB32).pixelColor(8, 8);
        check(!calledForManager && mgr.id == QLatin1String("virtualbox") &&
                  mgrCenter == QColor(0x22, 0x99, 0x54, 0xFF),
              "exact .desktop match (VirtualBox Manager) uses crisp .desktop icon without querying X11");
        check(vm.id == QLatin1String("virtualbox") && vm.appKey == QLatin1String("virtualbox") &&
                  vmCenter == QColor(0x00, 0x78, 0xD7, 0xFF),
              "VirtualBoxVM Windows VM receives its live X11 _NET_WM_ICON while clustering with VirtualBox");
        check(notepad.id == QLatin1String("notepad") && notepad.name == QLatin1String("Scratchpad"),
              "unrelated desktopFile 'notepad' does not false-match short 'note.desktop'");

        check(notepad.launchTarget.isEmpty() && !ball.dockModel()->launchFresh(notepad).ok,
              "a window without a catalog match cannot launch its desktop metadata");
        DockAppEntry unresolved = mgr;
        unresolved.windowId = QStringLiteral("invalid window");
        // A benign target that would launch successfully if treated as a command.
        unresolved.launchTarget = QStringLiteral("/bin/sh -c true");
        check(!ball.dockModel()->activateOrLaunch(unresolved).ok,
              "a malformed window identity ends an activation request");
        unresolved.windowId.clear();
        check(!ball.dockModel()->activateOrLaunch(unresolved).ok,
              "a missing identity on a running window cannot fall through to launch");
        for (const QString &invalid : {QString(1024 * 1024 + 1, QLatin1Char(' ')),
                                       QStringLiteral("{\"windows\":{}}"),
                                       QStringLiteral("[") + QStringLiteral("{},").repeated(256) + QStringLiteral("{}]")}) {
            ball.dockModel()->applyKWinWindowPayloadForTest(invalid);
            check(ball.dockModel()->openWindows().size() == 3,
                  "an invalid or over-budget window snapshot preserves previous state");
        }

        const int callsAfterFirst = x11Calls;
        ball.dockModel()->applyKWinWindowPayloadForTest(payload);
        check(x11Calls == callsAfterFirst,
              "cached X11 window icons avoid redundant X11 round-trips on focus switches");

        // Bumping iconRev invalidates cache and refreshes X11 icon
        QString payloadRev1 = payload;
        payloadRev1.replace(QStringLiteral("\"pid\": 1631884,\n                    \"iconRev\": 0"),
                            QStringLiteral("\"pid\": 1631884,\n                    \"iconRev\": 1"));
        ball.dockModel()->applyKWinWindowPayloadForTest(payloadRev1);
        check(x11Calls == callsAfterFirst + 1,
              "KWin iconChanged revision bump invalidates X11 icon cache and refreshes window icon");

        // Without X11 icon available (e.g. pure Wayland), VirtualBoxVM falls back to virtualbox.desktop icon
        ball.dockModel()->setX11WindowIconProviderForTest(
            [](quint32, const QString &, const QString &, const QString &) -> QIcon { return {}; });
        ball.dockModel()->applyKWinWindowPayloadForTest(payload);
        const DockAppEntry vmFallback = findByWinId(QStringLiteral("{vm-1}"));
        const QColor vmFallbackCenter = vmFallback.icon.pixmap(32, 32).toImage().convertToFormat(QImage::Format_ARGB32).pixelColor(16, 16);
        check(vmFallback.id == QLatin1String("virtualbox") &&
                  vmFallbackCenter == QColor(0x22, 0x99, 0x54, 0xFF),
              "VirtualBoxVM falls back cleanly to virtualbox.desktop icon when X11 _NET_WM_ICON is unavailable");

        ball.dockModel()->clearX11WindowIconProviderForTest();
        ball.dockModel()->clearDesktopSearchDirsForTest();
        ball.dockModel()->setOpenWindowsForTest({});
    }

    // ------------------------------------------------------------------------
    // 14. Wayland LayerShell scope avoids KWin WindowType::Normal / tiling hijack
    // ------------------------------------------------------------------------
    {
        check(FloatingWindow::waylandLayerScope() == QLatin1String("utility"),
              "Wayland LayerShell surfaces use KWin-recognized 'utility' scope instead of WindowType::Normal");
        const QPoint anchor = ball.anchorCenterGlobal().toPoint();
        ball.openSystemPopover(SystemPopover::TabHome);
        QApplication::processEvents();
        const QRect homeGeo = ball.systemPopover()->geometry();
        const int homeGap = qMin(qAbs(anchor.x() - homeGeo.right()), qAbs(homeGeo.left() - anchor.x()));
        check(ball.systemPopover()->isVisible() && homeGap <= 64,
              "Control Center popover positions adjacent to docked FloatingBall anchor");
        ball.openSystemPopover(SystemPopover::TabNotifications);
        QApplication::processEvents();
        const QRect notifGeo = ball.systemPopover()->geometry();
        const int notifGap = qMin(qAbs(anchor.x() - notifGeo.right()), qAbs(notifGeo.left() - anchor.x()));
        check(ball.systemPopover()->isVisible() && notifGap <= 64,
              "Notification Center popover positions adjacent to docked FloatingBall anchor");
        ball.systemPopover()->hide();
    }

    // ------------------------------------------------------------------------
    // 15. Linux KWin window-switch script handles keepBelow, raiseWindow,
    //     PerOutputVirtualDesktops, and never minimizes obscured windows
    // ------------------------------------------------------------------------
    {
        const QString toggleJs = AppDockModel::buildKWinWindowSwitchScript(
            QStringLiteral("{7c78e961-5aa6-4498-ae05-9f679b132955}"), true);
        check(toggleJs.contains(QStringLiteral("{7c78e961-5aa6-4498-ae05-9f679b132955}")) &&
                  toggleJs.contains(QStringLiteral("setCurrentDesktopForScreen(w.desktops[0],w.output)")) &&
                  toggleJs.contains(QStringLiteral("workspace.stackingOrder")) &&
                  toggleJs.contains(QStringLiteral("w.keepBelow=false")) &&
                  toggleJs.contains(QStringLiteral("workspace.raiseWindow")) &&
                  toggleJs.contains(QStringLiteral("if(true&&w===workspace.activeWindow&&!w.minimized&&onCurD&&!obscured)")),
              "toggle switch script uses (desktop, output) arg order and raises obscured/keepBelow windows");
        const QString activateJs = AppDockModel::buildKWinWindowSwitchScript(
            QStringLiteral("{7c78e961-5aa6-4498-ae05-9f679b132955}"), false);
        check(activateJs.contains(QStringLiteral("if(false&&w===workspace.activeWindow")),
              "activate-only script never minimizes the target window");
        check(AppDockModel::buildKWinWindowSwitchScript(QStringLiteral("';();'"), true).isEmpty() &&
                  !AppDockModel::buildKWinWindowSwitchScript(QStringLiteral("'; evil(); '"), true).contains(QStringLiteral("evil()")),
              "window-switch script sanitizes unsafe characters from window IDs");
    }
}
} // namespace TouchUxTest

#endif
