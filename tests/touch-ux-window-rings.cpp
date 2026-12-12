#include "touch-ux-test-support.h"

#include "floatingball.h"
#include "quickdeck.h"

#include <QApplication>
#include <QImage>
#include <QLineF>
#include <QMouseEvent>
#include <QPixmap>
#include <QSlider>
#include <QTimer>
#include <QtMath>
#include <cmath>

namespace TouchUxTest {
void runWindowRingSuite(QApplication &app, FloatingBall &ball, const QRect &bounds, char **argv)
{
    // ------------------------------------------------------------------------
    // 6. Inner Fixed Ring + Auto-Expanding All-Open-Windows Outer Rings (0 -> 12 -> 100 Windows!)
    //    + Directional Message Radar Dots + Mouse Middle-Click Window Close
    // ------------------------------------------------------------------------
    {
        ball.setStatusOrbMode(true);
        ball.setOrbitActions(FloatingBall::defaultOrbitActions());
        ball.expandFromEdge();
        // Dock cleanly on right edge like pk4 desktop default
        const QPointF rightTarget(bounds.right() - 12, bounds.center().y());
        QMouseEvent mDown(QEvent::MouseButtonPress, ball.rect().center(), ball.mapToGlobal(ball.rect().center()),
                          Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
        QMouseEvent mDrag(QEvent::MouseMove, rightTarget - QPointF(ball.pos()), rightTarget,
                          Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
        QMouseEvent mDrop(QEvent::MouseButtonRelease, rightTarget - QPointF(ball.pos()), rightTarget,
                          Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&ball, &mDown);
        app.sendEvent(&ball, &mDrag);
        app.sendEvent(&ball, &mDrop);
        waitMs(200);

        // A) 0 open windows -> ONLY Ring 0 (5 fixed system buttons)!
        ball.dockModel()->setOpenWindowsForTest({});
        ball.fanOverlay()->openTapFan();
        ball.fanOverlay()->syncProgress(1.0);
        app.processEvents();
        check(ball.fanOverlay()->activeRingCount() == 1 &&
                  ball.allOrbitSlotGlobalRects().size() == 5,
              "with 0 open windows, only the 5 fixed inner buttons are shown without filler apps");
        ball.closeFan(true);

        // B) 12 open windows (interleaved apps) -> stably clustered by app + directional message radar dot!
        QList<DockAppEntry> twelveWins;
        const QStringList sampleApps{QStringLiteral("kitty"), QStringLiteral("firefox"), QStringLiteral("code")};
        for (int i = 0; i < 12; ++i) {
            DockAppEntry w;
            w.id = sampleApps[i % 3];
            w.appKey = w.id;
            w.name = w.id.toUpper();
            w.caption = QStringLiteral("win-%1 — %2").arg(i + 1).arg(w.name);
            w.windowId = QStringLiteral("win-%1").arg(i + 1);
            w.running = true;
            w.active = (i == 0);
            w.demandsAttention = (i == 7); // win-8 (firefox) has an unread message!
            twelveWins.append(w);
        }
        const QImage ballBeforeMsg = ball.grab().toImage();
        ball.dockModel()->setOpenWindowsForTest(twelveWins);
        app.processEvents();

        // Verify fixed A->Z app clustering order (code, then firefox, then kitty)
        // while keeping per-window creation order intact within each app!
        const QList<DockAppEntry> clustered = ball.dockModel()->openWindows();
        check(clustered.size() == 12 &&
                  clustered[0].appKey == QLatin1String("code") &&
                  clustered[0].windowId == QLatin1String("win-3") &&
                  clustered[3].appKey == QLatin1String("code") &&
                  clustered[3].windowId == QLatin1String("win-12") &&
                  clustered[4].appKey == QLatin1String("firefox") &&
                  clustered[8].appKey == QLatin1String("kitty"),
              "openWindows stably clusters windows by app in fixed A->Z order while preserving intra-app window order");

        // Verify directional message radar dot on collapsed main ball!
        const QImage ballWithMsg = ball.grab().toImage();
        check(ball.attentionAnglesRad().size() == 1 && ballWithMsg != ballBeforeMsg,
              "notifying window projects a directional radar dot onto the collapsed circular main ball");

        // Open fan and verify the main-ball radar angle points straight to win-8's orb center!
        ball.fanOverlay()->openTapFan();
        ball.fanOverlay()->syncProgress(1.0);
        app.processEvents();
        int attnSlotIdx = -1;
        int closeSlotIdx12 = -1;
        int lastRing1Idx12 = -1;
        qreal maxRing1Y12 = -1e9;
        for (int i = 0; i < ball.fanOverlay()->slotsData().size(); ++i) {
            const RadialSlotItem &s = ball.fanOverlay()->slotsData()[i];
            if (s.kind == RadialSlotItem::AppSlot && s.app.windowId == QLatin1String("win-8")) {
                attnSlotIdx = i;
            }
            if (s.ringIndex == 1) {
                lastRing1Idx12 = i;
                maxRing1Y12 = qMax(maxRing1Y12, s.centerGlobal.y());
                if (s.id == QLatin1String("close_active")) {
                    closeSlotIdx12 = i;
                }
            }
        }
        check(attnSlotIdx >= 0 && ball.allOrbitSlotGlobalRects().size() == 18,
              "all 12 open windows expand in outer rings around the 5 fixed inner buttons plus fixed Ring-1 close orb");
        check(closeSlotIdx12 >= 0 && closeSlotIdx12 == lastRing1Idx12 &&
                  qAbs(ball.fanOverlay()->slotsData()[closeSlotIdx12].centerGlobal.y() - maxRing1Y12) < 1.0,
              "close_active orb is pinned as the final bottom-most slot of Ring 1 even when windows overflow to Ring 2");
        const QPointF closeCenter12 = ball.fanOverlay()->slotsData()[closeSlotIdx12].centerGlobal;
        const QPointF ballCenter = ball.anchorCenterGlobal();
        const double closeAngle12 = qRadiansToDegrees(std::atan2(closeCenter12.y() - ballCenter.y(),
                                                                 closeCenter12.x() - ballCenter.x()));
        const QPointF win8Center = ball.fanOverlay()->slotsData()[attnSlotIdx].centerGlobal;
        const double expectedDeg = qRadiansToDegrees(std::atan2(win8Center.y() - ballCenter.y(),
                                                                win8Center.x() - ballCenter.x()));
        const double radarDeg = qRadiansToDegrees(ball.attentionAnglesRad().first());
        double diffDeg = std::abs(expectedDeg - radarDeg);
        if (diffDeg > 180.0) diffDeg = 360.0 - diffDeg;
        check(diffDeg < 1.0,
              "directional radar dot on main ball aligns (< 1 deg) with notifying window's expanded orb position");

        // Hovering close_active reveals the active window name; Voronoi magnetic snap near it never misfires Close!
        ball.fanOverlay()->updateFinger(closeCenter12, closeSlotIdx12);
        check(ball.fanOverlay()->activeLabelText().contains(QStringLiteral("关闭当前")) &&
                  ball.fanOverlay()->activeLabelText().contains(QStringLiteral("KITTY")),
              "hovering close_active reveals active window name before closing");
        check(ball.fanOverlay()->hitSlotAtGlobal(closeCenter12, true) == closeSlotIdx12,
              "direct pointer hit on close_active selects it cleanly");
        const qreal closeR12 = ball.fanOverlay()->slotsData()[closeSlotIdx12].rectGlobal.width() * 0.5;
        const QPointF nearOutsideClose = closeCenter12 + QPointF(0.0, closeR12 + 12.0);
        check(ball.fanOverlay()->hitSlotAtGlobal(nearOutsideClose, true) != closeSlotIdx12,
              "magnetic Voronoi snap past Ring 0 excludes close_active so swipes never misfire Close");

        // Middle-clicking win-8 in TapFanMode closes that window in-place while keeping the fan open!
        const QPointF win8Local = win8Center - QPointF(ball.fanOverlay()->geometry().topLeft());
        QMouseEvent midDown(QEvent::MouseButtonPress, win8Local, win8Center,
                            Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier);
        QMouseEvent midUp(QEvent::MouseButtonRelease, win8Local, win8Center,
                          Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(ball.fanOverlay(), &midDown);
        app.sendEvent(ball.fanOverlay(), &midUp);
        app.processEvents();
        check(ball.dockModel()->openWindows().size() == 11 &&
                  ball.allOrbitSlotGlobalRects().size() == 17 &&
                  ball.attentionAnglesRad().isEmpty(),
              "PC middle-click closes window orb in-place and clears directional message radar dot");

        // Clicking outside collapses fan cleanly
        const QPointF outsideGlobal(bounds.left() + 12, bounds.top() + 12);
        const QPointF outsideLocal = outsideGlobal - QPointF(ball.fanOverlay()->geometry().topLeft());
        QMouseEvent outsideClick(QEvent::MouseButtonPress, outsideLocal, outsideGlobal,
                                 Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(ball.fanOverlay(), &outsideClick);
        waitMs(190);
        check(!ball.isOrbitVisible(), "clicking outside floating ball and fan automatically collapses the fan");

        // B2) Fixed Ring-1 tail muscle-memory check (4 windows) + tapping close_active closes active window!
        {
            QList<DockAppEntry> fourWins;
            const QStringList fourNames{QStringLiteral("Chrome"), QStringLiteral("Kitty"),
                                        QStringLiteral("Obsidian"), QStringLiteral("WeChat")};
            for (int i = 0; i < 4; ++i) {
                DockAppEntry w;
                w.id = fourNames[i].toLower();
                w.appKey = w.id;
                w.name = fourNames[i];
                w.caption = QStringLiteral("doc-%1 — %2").arg(i + 1).arg(w.name);
                w.windowId = QStringLiteral("four-%1").arg(i + 1);
                w.running = true;
                w.active = (i == 1); // Kitty is active
                fourWins.append(w);
            }
            ball.dockModel()->setOpenWindowsForTest(fourWins);
            ball.fanOverlay()->openTapFan();
            ball.fanOverlay()->syncProgress(1.0);
            app.processEvents();

            int closeIdx4 = -1;
            int lastRing1Idx4 = -1;
            for (int i = 0; i < ball.fanOverlay()->slotsData().size(); ++i) {
                const auto &s = ball.fanOverlay()->slotsData()[i];
                if (s.ringIndex == 1) {
                    lastRing1Idx4 = i;
                    if (s.id == QLatin1String("close_active")) closeIdx4 = i;
                }
            }
            check(closeIdx4 >= 0 && closeIdx4 == lastRing1Idx4 &&
                      ball.allOrbitSlotGlobalRects().size() == 10,
                  "4 open windows place close_active at the tail of Ring 1 (5 + 4 + 1 = 10 slots)");
            const QPointF closeCenter4 = ball.fanOverlay()->slotsData()[closeIdx4].centerGlobal;
            const double closeAngle4 = qRadiansToDegrees(std::atan2(closeCenter4.y() - ballCenter.y(),
                                                                    closeCenter4.x() - ballCenter.x()));
            double angleDrift = std::abs(closeAngle4 - closeAngle12);
            if (angleDrift > 180.0) angleDrift = 360.0 - angleDrift;
            check(angleDrift < 1.0,
                  "close_active stays anchored at the exact same Ring-1 tail angle across 4 vs 12 open windows");

            check(ball.fanOverlay()->grab().save(QString::fromLocal8Bit(argv[1]) + "/ring1-close-active-preview.png"),
                  "saved Ring-1 close_active rest preview outside source");
            ball.fanOverlay()->updateFinger(closeCenter4, closeIdx4);
            app.processEvents();
            check(ball.fanOverlay()->activeLabelText() == QStringLiteral("关闭当前 · Kitty"),
                  "hovering close_active displays exact active app name in callout pill");
            check(ball.fanOverlay()->grab().save(QString::fromLocal8Bit(argv[1]) + "/ring1-close-active-hover.png"),
                  "saved Ring-1 close_active hover preview outside source");

            // Tap close_active -> closes Kitty (active), keeps remaining 3 windows, collapses fan!
            const QPointF closeLocal4 = closeCenter4 - QPointF(ball.fanOverlay()->geometry().topLeft());
            QMouseEvent tapDown(QEvent::MouseButtonPress, closeLocal4, closeCenter4,
                                Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent tapUp(QEvent::MouseButtonRelease, closeLocal4, closeCenter4,
                              Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            app.sendEvent(ball.fanOverlay(), &tapDown);
            app.sendEvent(ball.fanOverlay(), &tapUp);
            waitMs(190);
            const auto remaining = ball.dockModel()->openWindows();
            bool kittyStillOpen = false;
            for (const auto &w : remaining) {
                if (w.windowId == QLatin1String("four-2")) kittyStillOpen = true;
            }
            check(remaining.size() == 3 && !kittyStillOpen && !ball.isOrbitVisible(),
                  "tapping Ring-1 close_active closes the active window, keeps others open, and collapses fan");
        }

        // C) Stress test: 100 open windows auto-distributed across multi-layer concentric arcs!
        QList<DockAppEntry> hundredWins;
        hundredWins.reserve(100);
        for (int i = 0; i < 100; ++i) {
            DockAppEntry w;
            w.id = sampleApps[i % 3];
            w.appKey = w.id;
            w.name = w.id.toUpper();
            w.caption = QStringLiteral("task-%1 — %2").arg(i + 1).arg(w.name);
            w.windowId = QStringLiteral("w100-%1").arg(i + 1);
            w.running = true;
            hundredWins.append(w);
        }
        ball.dockModel()->setOpenWindowsForTest(hundredWins);
        ball.fanOverlay()->openTapFan();
        ball.fanOverlay()->syncProgress(1.0);
        app.processEvents();

        const QList<QRectF> all100 = ball.allOrbitSlotGlobalRects();
        int closeIdx100 = -1;
        int lastRing1Idx100 = -1;
        for (int i = 0; i < ball.fanOverlay()->slotsData().size(); ++i) {
            const auto &s = ball.fanOverlay()->slotsData()[i];
            if (s.ringIndex == 1) {
                lastRing1Idx100 = i;
                if (s.id == QLatin1String("close_active")) closeIdx100 = i;
            }
        }
        bool all100Valid = (all100.size() == 106 && ball.fanOverlay()->activeRingCount() >= 5 &&
                            closeIdx100 >= 0 && closeIdx100 == lastRing1Idx100);
        for (int i = 0; i < all100.size(); ++i) {
            const QRect r = all100[i].toAlignedRect();
            all100Valid = all100Valid && bounds.adjusted(-2, -2, 2, 2).contains(r);
            for (int j = i + 1; j < all100.size(); ++j) {
                const qreal minCenterDist = (all100[i].width() + all100[j].width()) * 0.5 + 1.5;
                all100Valid = all100Valid &&
                              (QLineF(all100[i].center(), all100[j].center()).length() >= minCenterDist);
            }
        }
        check(all100Valid, "100 open windows auto-distribute across concentric rings strictly inside screen bounds with zero overlap");
        check(ball.fanOverlay()->grab().save(QString::fromLocal8Bit(argv[1]) + "/multi-ring-100-windows.png"),
              "100-window multi-ring layout preview saved outside source");
        ball.closeFan(true);
        ball.dockModel()->setOpenWindowsForTest({});

        // Verify classic non-status sphere audio sync & QuickDeck slider sync
        ball.setStatusOrbMode(false);
        ball.setSystemAudioState(87, false);
        const QImage unmutedImg = ball.grab().toImage();
        ball.setSystemAudioState(87, true);
        check(ball.isSystemMuted(), "FloatingBall tracks system muted state");
        const QImage mutedImg = ball.grab().toImage();
        check(mutedImg == unmutedImg, "classic FloatingBall sphere keeps clean obsidian look without mute shift");

        QuickDeck *deck = ball.quickDeck();
        auto *slider = deck->findChild<QSlider *>("deckVolumeSlider");
        auto *volumeWrite = deck->findChild<QTimer *>("deckVolumeWriteTimer");
        check(slider != nullptr, "QuickDeck volume slider accessible");
        check(volumeWrite != nullptr, "QuickDeck volume write timer accessible");
        // Exercise the immediate UI signals without writing to the host audio device.
        slider->setValue(55);
        volumeWrite->stop();
        app.processEvents();
        check(!ball.isSystemMuted() && ball.systemVolume() == 55,
              "dragging QuickDeck volume slider clears mute indicator on FloatingBall immediately");
        slider->setValue(0);
        volumeWrite->stop();
        app.processEvents();
        check(ball.isSystemMuted(), "dragging QuickDeck volume slider to 0 sets mute indicator on FloatingBall");
    }
}
} // namespace TouchUxTest
