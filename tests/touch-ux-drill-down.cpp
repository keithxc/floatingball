#include "touch-ux-test-support.h"

#include "applauncher.h"
#include "floatingball.h"
#include "systempopover.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMouseEvent>
#include <QPixmap>
#include <QTemporaryDir>

namespace TouchUxTest {
void runDrillDownSuite(QApplication &app, FloatingBall &ball, const QRect &bounds,
                      const QTemporaryDir &temp, char **argv)
{
    // ------------------------------------------------------------------------
    // 10. Fluid Continuous-Drag Drill-Down + Backtrack to ← Breadcrumb
    // ------------------------------------------------------------------------
    {
        ball.setStatusOrbMode(true);
        ball.setOrbitActions(FloatingBall::defaultOrbitActions());
        ball.dockModel()->setOpenWindowsForTest({});
        ball.fanOverlay()->openTapFan();
        ball.fanOverlay()->syncProgress(1.0);
        app.processEvents();
        check(ball.orbitSlotGlobalRects().size() == 5 && ball.allOrbitSlotGlobalRects().size() == 5,
              "root displays clean 5 fixed inner hubs when 0 windows are open");
        check(ball.fanOverlay()->highlightedSlot() == -1 && ball.fanOverlay()->activeLabelText().isEmpty(),
              "expanded fan shows zero text labels at rest until pointing/sliding onto an orb");
        ball.fanOverlay()->drillInto(QStringLiteral("tools"), QStringLiteral("工具"),
                                     QColor("#86e0b8"), QPointF(bounds.center()));
        app.processEvents();
        check(ball.fanOverlay()->isDrilled() && ball.fanOverlay()->slotsData().size() >= 9,
              "drilling into Tools hub opens clean single ring with ← backtrack orb");
        // Wait past anti-bounce cooldown then drag finger onto ← backtrack orb to pop back!
        waitMs(230);
        QPointF backCenter;
        for (const RadialSlotItem &s : ball.fanOverlay()->slotsData()) {
            if (s.kind == RadialSlotItem::BackSlot) { backCenter = s.centerGlobal; break; }
        }
        ball.fanOverlay()->handleContinuousDragAt(backCenter);
        app.processEvents();
        check(!ball.fanOverlay()->isDrilled(),
              "sliding continuously onto ← backtrack orb returns cleanly to root level without releasing");
        ball.closeFan(true);

        // Verify sliding across Ring 0 › hub (托盘 › / 工具 ›) toward Ring 1 open windows
        // NEVER auto-opens the 1st-level sub-ball during the slide, while releasing on it DOES!
        {
            check(ball.setOrbitActions({QStringLiteral("launcher"), QStringLiteral("sys_hub"),
                                        QStringLiteral("tray_hub"), QStringLiteral("overview"),
                                        QStringLiteral("tools_hub")}),
                  "configured pk4 5-slot inner ring with tray_hub and tools_hub");
            QList<DockAppEntry> outerWins;
            for (int i = 0; i < 6; ++i) {
                DockAppEntry w;
                w.id = QStringLiteral("chrome");
                w.appKey = w.id;
                w.name = QStringLiteral("Chrome");
                w.caption = QStringLiteral("Tab %1 — Chrome").arg(i + 1);
                w.windowId = QStringLiteral("slide-win-%1").arg(i + 1);
                w.running = true;
                outerWins.append(w);
            }
            ball.dockModel()->setOpenWindowsForTest(outerWins);
            app.processEvents();

            const QPointF startLocal(ball.rect().center());
            const QPointF startGlobal = ball.mapToGlobal(startLocal.toPoint());
            QMouseEvent pDown(QEvent::MouseButtonPress, startLocal, startGlobal,
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            app.sendEvent(&ball, &pDown);
            const qreal pullX = (ball.dockSide() == FloatingBall::DockLeft) ? 28.0 : -28.0;
            const QPointF pullPt = startGlobal + QPointF(pullX, 0.0);
            QMouseEvent pPull(QEvent::MouseMove, pullPt - QPointF(ball.pos()), pullPt,
                              Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            app.sendEvent(&ball, &pPull);

            QPointF trayHubCenter;
            QPointF outerWinCenter;
            for (const RadialSlotItem &s : ball.fanOverlay()->slotsData()) {
                if (s.id == QLatin1String("tray_hub")) trayHubCenter = s.centerGlobal;
                if (s.kind == RadialSlotItem::AppSlot && outerWinCenter.isNull()) outerWinCenter = s.centerGlobal;
            }
            check(!trayHubCenter.isNull() && !outerWinCenter.isNull(),
                  "located Ring 0 tray_hub and Ring 1 outer window slot for slide-through test");

            // Slide directly onto tray_hub AND pause 460ms -> must NOT auto-open 1st-level sub-ball!
            QMouseEvent onHub(QEvent::MouseMove, trayHubCenter - QPointF(ball.pos()), trayHubCenter,
                              Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            app.sendEvent(&ball, &onHub);
            waitMs(460);
            check(!ball.fanOverlay()->isDrilled() && !ball.fanOverlay()->activeLabelText().isEmpty(),
                  "sliding onto or pausing over Ring 0 › hub shows hover label without auto-opening sub-ball");

            // Continue sliding outward onto Ring 1 open window -> cleanly highlights outer window!
            QMouseEvent onOuterWin(QEvent::MouseMove, outerWinCenter - QPointF(ball.pos()), outerWinCenter,
                                   Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            app.sendEvent(&ball, &onOuterWin);
            const int hl = ball.fanOverlay()->highlightedSlot();
            check(!ball.fanOverlay()->isDrilled() && hl >= 0 &&
                      ball.fanOverlay()->slotsData()[hl].kind == RadialSlotItem::AppSlot,
                  "sliding past Ring 0 smoothly highlights Ring 1 open window without Ring 0 snag");

            // Cancel on center, then verify releasing directly on tray_hub DOES open its sub-ball!
            QMouseEvent backCenterEv(QEvent::MouseMove, startLocal, startGlobal,
                                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent relCenterEv(QEvent::MouseButtonRelease, startLocal, startGlobal,
                                    Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            app.sendEvent(&ball, &backCenterEv);
            app.sendEvent(&ball, &relCenterEv);

            app.sendEvent(&ball, &pDown);
            app.sendEvent(&ball, &pPull);
            app.sendEvent(&ball, &onHub);
            QMouseEvent relOnHub(QEvent::MouseButtonRelease, trayHubCenter - QPointF(ball.pos()), trayHubCenter,
                                 Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            app.sendEvent(&ball, &relOnHub);
            app.processEvents();
            check(ball.fanOverlay()->isDrilled() &&
                      ball.fanOverlay()->overlayMode() == RadialFanOverlay::TapFanMode,
                  "releasing directly on Ring 0 › hub intentionally opens its expandable sub-ball");
            ball.closeFan(true);
            ball.dockModel()->setOpenWindowsForTest({});
        }

        // Verify sys_hub directly reveals macOS/iOS-style Control Center (PageHome)
        // with inline Wi-Fi / Bluetooth / Mihomo subpages and auto-hiding MPRIS bar
        ball.executeAction(QStringLiteral("sys_hub"));
        app.processEvents();
        check(ball.systemPopover() != nullptr && ball.systemPopover()->isVisible() &&
                  ball.systemPopover()->currentPage() == SystemPopover::PageHome,
              "sys_hub opens unified Control Center directly on Bento Home page");
        check(ball.systemPopover()->grab().save(QString::fromLocal8Bit(argv[1]) + "/control-center-home-preview.png"),
              "saved Obsidian Liquid Glass Control Center Home preview outside source");
        ball.systemPopover()->showPage(SystemPopover::PageHotspot);
        app.processEvents();
        check(ball.systemPopover()->currentPage() == SystemPopover::PageHotspot &&
                  !ball.systemPopover()->defaultHotspotSsid().isEmpty(),
              "Control Center drills inline into Hotspot subpage with hostname default SSID");
        ball.systemPopover()->showPage(SystemPopover::PageMihomo);
        app.processEvents();
        check(ball.systemPopover()->currentPage() == SystemPopover::PageMihomo,
              "Control Center drills inline into Mihomo subpage");
        ball.systemPopover()->showPage(SystemPopover::PageHome);
        ball.systemPopover()->setMprisPreviewForTest(QStringLiteral("Test Track"), QStringLiteral("Test Artist"), true);
        app.processEvents();
        check(ball.systemPopover()->currentPage() == SystemPopover::PageHome,
              "Control Center returns cleanly to Home page with MPRIS preview active");
        ball.executeAction(QStringLiteral("sys_hub"));
        app.processEvents();
        check(!ball.systemPopover()->isVisible(),
              "re-triggering sys_hub toggles Control Center closed");

        // Verify launcher action opens centered macOS Tahoe-style AppLauncherPopover
        ball.executeAction(QStringLiteral("launcher"));
        app.processEvents();
        check(ball.appLauncher() != nullptr && ball.appLauncher()->isVisible(),
              "launcher action opens centered AppLauncherPopover");
        ball.executeAction(QStringLiteral("launcher"));
        app.processEvents();
        check(!ball.appLauncher()->isVisible(),
              "re-triggering launcher toggles AppLauncherPopover closed");

#ifdef Q_OS_LINUX
        // Verify AppLauncher auto-refreshes across NixOS atomic symlink swaps,
        // mutable .desktop add/remove, and higher-priority NoDisplay overrides!
        {
            const QString catRoot = temp.path() + QStringLiteral("/launcher-catalog");
            const QString localDir = catRoot + QStringLiteral("/local");
            const QString gen1Dir = catRoot + QStringLiteral("/gen1");
            const QString gen2Dir = catRoot + QStringLiteral("/gen2");
            const QString curLink = catRoot + QStringLiteral("/current");
            QDir().mkpath(localDir);
            QDir().mkpath(gen1Dir);
            QDir().mkpath(gen2Dir);

            auto writeDesktop = [](const QString &path, const QString &name, bool noDisplay = false) {
                QFile f(path);
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                    f.write("[Desktop Entry]\nType=Application\n");
                    f.write(QStringLiteral("Name=%1\nExec=/bin/true\nCategories=Utility;\n").arg(name).toUtf8());
                    if (noDisplay) f.write("NoDisplay=true\n");
                }
            };
            writeDesktop(gen1Dir + QStringLiteral("/alpha-app.desktop"), QStringLiteral("AlphaApp"));
            writeDesktop(gen2Dir + QStringLiteral("/beta-app.desktop"), QStringLiteral("BetaApp"));
            check(QFile::link(gen1Dir, curLink), "created initial generation symlink for AppLauncher test");

            ball.dockModel()->setDesktopSearchDirsForTest({localDir, curLink});
            ball.appLauncher()->setAutoDismissEnabled(false);
            ball.appLauncher()->reveal(bounds.center(), false);
            app.processEvents();
            check(ball.appLauncher()->visibleAppIds().contains(QStringLiteral("alpha-app")) &&
                      !ball.appLauncher()->visibleAppIds().contains(QStringLiteral("beta-app")),
                  "AppLauncher lists initial generation desktop entries");

            // Simulate NixOS switch swapping symlink target while launcher is open
            QFile::remove(curLink);
            check(QFile::link(gen2Dir, curLink), "swapped generation symlink to gen2");
            check(ball.dockModel()->refreshInstalledCatalog(true),
                  "AppDockModel detects symlink generation swap via canonical path fingerprint");
            app.processEvents();
            check(!ball.appLauncher()->visibleAppIds().contains(QStringLiteral("alpha-app")) &&
                      ball.appLauncher()->visibleAppIds().contains(QStringLiteral("beta-app")),
                  "visible AppLauncher live-updates immediately when generation symlink swaps");

            // Add app in mutable local dir & hide beta-app via higher-priority NoDisplay override
            writeDesktop(localDir + QStringLiteral("/gamma-app.desktop"), QStringLiteral("GammaApp"));
            writeDesktop(localDir + QStringLiteral("/beta-app.desktop"), QStringLiteral("BetaApp"), true);
            check(ball.dockModel()->refreshInstalledCatalog(true),
                  "AppDockModel detects mutable directory desktop entry additions and overrides");
            app.processEvents();
            check(ball.appLauncher()->visibleAppIds().contains(QStringLiteral("gamma-app")) &&
                      !ball.appLauncher()->visibleAppIds().contains(QStringLiteral("beta-app")),
                  "AppLauncher shows added app and respects higher-priority NoDisplay masking");

            // Remove gamma-app and verify it disappears on refresh
            QFile::remove(localDir + QStringLiteral("/gamma-app.desktop"));
            check(ball.dockModel()->refreshInstalledCatalog(true),
                  "AppDockModel detects removed desktop entry");
            app.processEvents();
            check(!ball.appLauncher()->visibleAppIds().contains(QStringLiteral("gamma-app")),
                  "AppLauncher removes uninstalled app automatically");

            // Duplicate Name+Exec aliases collapse into one entry, and NotShowIn=KDE hides on KDE
            {
                const QByteArray prevDesktop = qgetenv("XDG_CURRENT_DESKTOP");
                qputenv("XDG_CURRENT_DESKTOP", "KDE");
                auto writeRaw = [](const QString &path, const QByteArray &content) {
                    QFile f(path);
                    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(content);
                };
                writeRaw(localDir + QStringLiteral("/md.obsidian.Obsidian.desktop"),
                         "[Desktop Entry]\nType=Application\nName=Obsidian\nExec=obsidian %u\n");
                writeRaw(localDir + QStringLiteral("/obsidian.desktop"),
                         "[Desktop Entry]\nType=Application\nName=Obsidian\nExec=obsidian %u\n");
                writeRaw(localDir + QStringLiteral("/kdesystemsettings.desktop"),
                         "[Desktop Entry]\nType=Application\nName=KDE System Settings\nExec=systemsettings\nNotShowIn=KDE;\n");
                writeRaw(localDir + QStringLiteral("/systemsettings.desktop"),
                         "[Desktop Entry]\nType=Application\nName=System Settings\nExec=systemsettings\nOnlyShowIn=KDE;\n");
                check(ball.dockModel()->refreshInstalledCatalog(true),
                      "AppDockModel refreshes catalog after adding alias and NotShowIn entries");
                app.processEvents();
                const QStringList ids = ball.appLauncher()->visibleAppIds();
                int obsidianCount = 0;
                for (const QString &id : ids) {
                    if (id.contains(QStringLiteral("obsidian"), Qt::CaseInsensitive)) ++obsidianCount;
                }
                check(obsidianCount == 1,
                      "AppLauncher collapses duplicate Name+Exec desktop aliases (e.g. Obsidian) to one tile");
                check(ids.contains(QStringLiteral("systemsettings"))
                          && !ids.contains(QStringLiteral("kdesystemsettings")),
                      "AppLauncher honors XDG OnlyShowIn/NotShowIn (hides kdesystemsettings under KDE)");
                if (prevDesktop.isNull()) qunsetenv("XDG_CURRENT_DESKTOP");
                else qputenv("XDG_CURRENT_DESKTOP", prevDesktop);
            }

            // Verify KeyDeck-style A-Z / Pinyin wave rail math & near-orb auto-edge mirroring
            check(AppLauncherWave::sectionCharFor(QStringLiteral("Obsidian")) == QLatin1Char('O')
                      && AppLauncherWave::sectionCharFor(QStringLiteral("微信")) == QLatin1Char('W')
                      && AppLauncherWave::sectionCharFor(QStringLiteral("4G")) == QLatin1Char('#'),
                  "AppLauncherWave buckets ASCII, Chinese Pinyin, and numeric app names cleanly");
            check(AppLauncherWave::railBucket(0.0, 400.0, 10) == 0
                      && AppLauncherWave::railBucket(400.0, 400.0, 10) == 9
                      && AppLauncherWave::fineApp(2, 56.0, 8) == 4
                      && AppLauncherWave::fineApp(2, -200.0, 8) == 0,
                  "AppLauncherWave 2-gear bucket and fine-picking math stays in bounds");
            {
                AppLauncherWave::Spring1D sp{0.0, 2.8, 1.0, 440.0, 24.5};
                qreal peak = 0.0;
                bool settled = false;
                for (int i = 0; i < 120; ++i) {
                    const bool moving = sp.step(0.008);
                    peak = qMax(peak, sp.value);
                    if (!moving) { settled = true; break; }
                }
                check(peak > 1.02 && peak < 1.25 && settled && qAbs(sp.value - 1.0) < 0.003,
                      "AppLauncherWave::Spring1D produces elastic overshoot and settles smoothly to target");
            }

            // Verify 4-edge nearestEdge math, flush 4-edge docking, bezel touch forwarding & slide-to-select stay
            check(AppLauncherWave::nearestEdge(QPoint(bounds.right() - 10, bounds.center().y()), bounds)
                      == AppLauncherWave::RailEdge::Right
                  && AppLauncherWave::nearestEdge(QPoint(bounds.left() + 10, bounds.center().y()), bounds)
                      == AppLauncherWave::RailEdge::Left
                  && AppLauncherWave::nearestEdge(QPoint(bounds.center().x(), bounds.top() + 10), bounds)
                      == AppLauncherWave::RailEdge::Top
                  && AppLauncherWave::nearestEdge(QPoint(bounds.center().x(), bounds.bottom() - 10), bounds)
                      == AppLauncherWave::RailEdge::Bottom,
                  "AppLauncherWave::nearestEdge resolves Right, Left, Top, and Bottom screen edges");

            auto *rail = dynamic_cast<AppLauncherWave::AlphabetWaveRail *>(
                ball.appLauncher()->findChild<QWidget *>(QStringLiteral("launcherWaveRail")));
            check(rail != nullptr, "AppLauncher exposes AlphabetWaveRail scrubber");
            if (rail) {
                ball.appLauncher()->reveal(QPoint(bounds.right() - 20, bounds.center().y()), false);
                app.processEvents();
                check(rail->railEdge() == AppLauncherWave::RailEdge::Right
                          && ball.appLauncher()->geometry().right() == bounds.right()
                          && rail->height() > rail->width(),
                      "Right edge docks launcher flush to right screen edge with vertical wave rail");
                {
                    // Touching pixel-0 of the right screen bezel forwards seamlessly into the wave rail
                    const QPointF bezelPt(ball.appLauncher()->width() - 2.0, ball.appLauncher()->height() * 0.55);
                    QMouseEvent bDown(QEvent::MouseButtonPress, bezelPt, ball.appLauncher()->mapToGlobal(bezelPt),
                                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QMouseEvent bUp(QEvent::MouseButtonRelease, bezelPt, ball.appLauncher()->mapToGlobal(bezelPt),
                                    Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(ball.appLauncher(), &bDown);
                    const bool engaged = rail->isScrubbing();
                    QApplication::sendEvent(ball.appLauncher(), &bUp);
                    app.processEvents();
                    check(engaged && !rail->isScrubbing(),
                          "Pressing pixel-0 of the docked screen bezel forwards directly into AlphabetWaveRail");
                }

                ball.appLauncher()->reveal(QPoint(bounds.left() + 20, bounds.center().y()), false);
                app.processEvents();
                check(rail->railEdge() == AppLauncherWave::RailEdge::Left
                          && ball.appLauncher()->geometry().left() == bounds.left()
                          && rail->height() > rail->width(),
                      "Left edge docks launcher flush to left screen edge with mirrored vertical wave rail");

                const int topAnchorX = bounds.left() + bounds.width() / 4;
                ball.appLauncher()->reveal(QPoint(topAnchorX, bounds.top() + 20), false);
                app.processEvents();
                const int topRailCenterX = rail->mapToGlobal(rail->rect().center()).x();
                check(ball.appLauncher()->dockEdge() == AppLauncherWave::RailEdge::Top
                          && ball.appLauncher()->geometry().top() == bounds.top()
                          && rail->railEdge() == AppLauncherWave::RailEdge::Left
                          && rail->height() > rail->width()
                          && qAbs(topRailCenterX - topAnchorX) <= 18,
                      "Top edge docks flush to top bezel with upright vertical rail aligned under orb X");

                const int botAnchorX = bounds.left() + (bounds.width() * 3) / 4;
                ball.appLauncher()->reveal(QPoint(botAnchorX, bounds.bottom() - 20), false);
                app.processEvents();
                const int botRailCenterX = rail->mapToGlobal(rail->rect().center()).x();
                check(ball.appLauncher()->dockEdge() == AppLauncherWave::RailEdge::Bottom
                          && ball.appLauncher()->geometry().bottom() == bounds.bottom()
                          && rail->railEdge() == AppLauncherWave::RailEdge::Right
                          && rail->height() > rail->width()
                          && qAbs(botRailCenterX - botAnchorX) <= 18,
                      "Bottom edge docks flush to bottom bezel with upright vertical rail aligned under orb X");
            }

            ball.appLauncher()->hide();
            ball.appLauncher()->setAutoDismissEnabled(true);
            ball.dockModel()->clearDesktopSearchDirsForTest();
        }
#endif
    }
}
} // namespace TouchUxTest
