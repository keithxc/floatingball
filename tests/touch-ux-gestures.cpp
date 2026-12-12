#include "touch-ux-test-support.h"

#include "clipboardbubble.h"
#include "floatingball.h"
#include "quickdeck.h"

#include <QApplication>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QPixmap>

namespace TouchUxTest {
void runGestureSuite(QApplication &app, FloatingBall &ball, const QRect &bounds, char **argv)
{
    // ------------------------------------------------------------------------
    // 1. Xiaomi Mi 5 Press-Slide-Release (FlickSelect) in One Continuous Stroke
    // ------------------------------------------------------------------------
    {
        ball.expandFromEdge();
        const QPointF startLocal(ball.rect().center());
        const QPointF startGlobal = ball.mapToGlobal(startLocal.toPoint());

        // Press down
        QMouseEvent down(QEvent::MouseButtonPress, startLocal, startGlobal,
                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &down);
        check(ball.gestureMode() == FloatingBall::GesturePressed, "press enters GesturePressed awaiting pull or hold");

        // Immediate inward pull (>= 10px before 380ms hold) -> opens FlickFanMode!
        const qreal pullDir = (ball.dockSide() < 0) ? 1.0 : -1.0;
        const QPointF pullGlobal = startGlobal + QPointF(pullDir * 32.0, 0.0);
        const QPointF pullLocal = pullGlobal - QPointF(ball.pos());
        QMouseEvent pullMove(QEvent::MouseMove, pullLocal, pullGlobal,
                             Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &pullMove);

        check(ball.gestureMode() == FloatingBall::GestureFlickFan &&
                  ball.fanOverlay()->overlayMode() == RadialFanOverlay::FlickFanMode &&
                  ball.orbitSlotGlobalRects().size() == 5,
              "immediate pull opens single-canvas Xiaomi Mi 5 FlickFan without waiting for hold");

        // Slide onto slot 3 ("clipboard") and release -> opens ClipboardBubble in one stroke!
        const QPointF clipSlotCenter = ball.orbitSlotGlobalRects().at(3).center();
        const QPointF clipLocal = clipSlotCenter - QPointF(ball.pos());
        QMouseEvent slideToClip(QEvent::MouseMove, clipLocal, clipSlotCenter,
                                Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &slideToClip);
        check(ball.fanOverlay()->highlightedSlot() == 3,
              "sliding finger onto slot 3 magnetizes and highlights Clipboard slot");

        QMouseEvent releaseOnClip(QEvent::MouseButtonRelease, clipLocal, clipSlotCenter,
                                  Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&ball, &releaseOnClip);
        app.processEvents();

        check(ball.gestureMode() == FloatingBall::GestureIdle &&
                  !ball.isOrbitVisible() &&
                  ball.clipboardBubble()->isVisible(),
              "releasing on Clipboard slot triggers ClipboardBubble and collapses fan in a single stroke");
        ball.clipboardBubble()->hide();

        // Slide onto slot 4 ("deck") and release -> opens QuickDeck in one stroke!
        QMouseEvent down2(QEvent::MouseButtonPress, startLocal, startGlobal,
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &down2);
        QMouseEvent pull2(QEvent::MouseMove, pullLocal, pullGlobal,
                          Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &pull2);
        const QPointF deckCenter = ball.orbitSlotGlobalRects().at(4).center();
        const QPointF deckLocal = deckCenter - QPointF(ball.pos());
        QMouseEvent slideToDeck(QEvent::MouseMove, deckLocal, deckCenter,
                                Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &slideToDeck);
        QMouseEvent releaseOnDeck(QEvent::MouseButtonRelease, deckLocal, deckCenter,
                                  Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&ball, &releaseOnDeck);
        app.processEvents();
        check(ball.quickDeck()->isVisible() && !ball.isOrbitVisible(),
              "releasing on Deck slot opens QuickDeck and collapses fan");

        // Slide out then back to center ball (< 26px) -> cancels cleanly!
        ball.quickDeck()->hide();
        QMouseEvent down3(QEvent::MouseButtonPress, startLocal, startGlobal,
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &down3);
        QMouseEvent pull3(QEvent::MouseMove, pullLocal, pullGlobal,
                          Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &pull3);
        QMouseEvent slideBack(QEvent::MouseMove, startLocal, startGlobal,
                              Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &slideBack);
        check(ball.fanOverlay()->highlightedSlot() == -1,
              "returning finger to center ball clears slot selection");
        QMouseEvent releaseCancel(QEvent::MouseButtonRelease, startLocal, startGlobal,
                                  Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&ball, &releaseCancel);
        check(!ball.quickDeck()->isVisible() && !ball.clipboardBubble()->isVisible() && !ball.isOrbitVisible(),
              "releasing back on center ball cancels without triggering any action");
    }

    // ------------------------------------------------------------------------
    // 2. Seamless fooView Crosshair Handoff + Dwell-to-Rect + Cancel
    // ------------------------------------------------------------------------
    {
        ball.expandFromEdge();
        const QPointF startLocal(ball.rect().center());
        const QPointF startGlobal = ball.mapToGlobal(startLocal.toPoint());
        const qreal pullDir = (ball.dockSide() < 0) ? 1.0 : -1.0;

        QMouseEvent down(QEvent::MouseButtonPress, startLocal, startGlobal,
                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &down);

        // First enter FlickFan
        const QPointF midGlobal = startGlobal + QPointF(pullDir * 40.0, 0.0);
        QMouseEvent pull(QEvent::MouseMove, midGlobal - QPointF(ball.pos()), midGlobal,
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &pull);
        check(ball.gestureMode() == FloatingBall::GestureFlickFan, "entered FlickFan before outer pull");

        // Pull past fanOuterRadius + 48 -> seamless transition into fooView CrosshairAim!
        const qreal farDist = ball.fanOverlay()->fanOuterRadius() + 90.0;
        const QPointF aimGlobal(qBound(qreal(bounds.left() + 80), startGlobal.x() + pullDir * farDist,
                                       qreal(bounds.right() - 80)),
                                bounds.center().y());
        QMouseEvent pullFar(QEvent::MouseMove, aimGlobal - QPointF(ball.pos()), aimGlobal,
                            Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &pullFar);
        check(ball.gestureMode() == FloatingBall::GestureCrosshairAim &&
                  ball.fanOverlay()->overlayMode() == RadialFanOverlay::CrosshairAimMode,
              "pulling past fan outer ring seamlessly transitions into fooView CrosshairAimMode");

        // Slide back inside fan radius BEFORE dwell completes -> seamlessly returns to FlickFan!
        QMouseEvent slideIn(QEvent::MouseMove, midGlobal - QPointF(ball.pos()), midGlobal,
                            Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &slideIn);
        check(ball.gestureMode() == FloatingBall::GestureFlickFan &&
                  ball.fanOverlay()->overlayMode() == RadialFanOverlay::FlickFanMode,
              "sliding back inside fan ring before dwelling returns smoothly to FlickFan");

        // Pull out again and DWELL steady for 360ms -> arms live CrosshairRectMode!
        app.sendEvent(&ball, &pullFar);
        waitMs(370);
        check(ball.gestureMode() == FloatingBall::GestureCrosshairRect &&
                  ball.fanOverlay()->overlayMode() == RadialFanOverlay::CrosshairRectMode,
              "dwelling steady for 320ms arms fooView live region selection rectangle");

        const QPointF boxEnd = aimGlobal + QPointF(pullDir * 120.0, 80.0);
        QMouseEvent dragBox(QEvent::MouseMove, boxEnd - QPointF(ball.pos()), boxEnd,
                            Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &dragBox);
        check(ball.fanOverlay()->grab().save(QString::fromLocal8Bit(argv[1]) + "/crosshair-rect.png"),
              "fooView crosshair live crop rectangle rendered cleanly");

        // Right-click cancels crosshair cleanly without capturing
        QMouseEvent rightCancel(QEvent::MouseButtonPress, boxEnd - QPointF(ball.pos()), boxEnd,
                                Qt::RightButton, Qt::RightButton | Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &rightCancel);
        check(ball.gestureMode() == FloatingBall::GestureIdle && !ball.fanOverlay()->isVisible(),
              "secondary press cancels fooView crosshair cleanly");
    }

    // ------------------------------------------------------------------------
    // 3. Stationary Hold (380ms) -> Reposition + Edge Snap + Vertical Capsule Morph
    // ------------------------------------------------------------------------
    {
        ball.setStatusOrbMode(true);
        ball.setAutoHideEnabled(true);
        ball.expandFromEdge();
        const QPointF startLocal(ball.rect().center());
        const QPointF startGlobal = ball.mapToGlobal(startLocal.toPoint());

        QMouseEvent down(QEvent::MouseButtonPress, startLocal, startGlobal,
                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &down);
        waitMs(420);
        check(ball.gestureMode() == FloatingBall::GestureMoveBall && !ball.isOrbitVisible(),
              "stationary 380ms hold picks up ball for repositioning without opening radial fan");

        // Drag to left side at 35% height and release -> snaps to left edge!
        const QPointF leftTarget(bounds.left() + 45, bounds.top() + bounds.height() * 0.35);
        QMouseEvent dragLeft(QEvent::MouseMove, leftTarget - QPointF(ball.pos()), leftTarget,
                             Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &dragLeft);
        QMouseEvent dropLeft(QEvent::MouseButtonRelease, leftTarget - QPointF(ball.pos()), leftTarget,
                             Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&ball, &dropLeft);
        waitMs(220);
        check(ball.dockSide() == -1 && ball.x() == bounds.left() && ball.width() == ball.height(),
              "dropping repositioned ball on left half snaps cleanly as primary circle to left screen edge");

        const int fullDiameter = ball.width();
        QEvent leaveEv(QEvent::Leave);
        app.sendEvent(&ball, &leaveEv);
        waitMs(2400);
        check(ball.isEdgeTucked() && ball.width() < fullDiameter && ball.height() > fullDiameter && ball.x() == bounds.left(),
              "when optional idle auto-hide is enabled, docked circle morphs into slim vertical edge capsule");
        check(ball.grab().save(QString::fromLocal8Bit(argv[1]) + "/edge-vertical-capsule.png"),
              "tucked vertical edge capsule preview saved outside source");

        QPointF tuckPt(ball.rect().center());
        QEnterEvent enterEv(tuckPt, tuckPt, ball.mapToGlobal(tuckPt.toPoint()));
        app.sendEvent(&ball, &enterEv);
        check(!ball.isEdgeTucked() && ball.width() == fullDiameter && ball.height() == fullDiameter && ball.x() == bounds.left(),
              "approaching idle-tucked capsule immediately restores primary circular ball");
        ball.setAutoHideEnabled(false);

        // Verify Fullscreen Video / Game Auto-Tuck into Vertical Capsule & Auto-Restore!
        ball.dockModel()->setActiveFullscreenForTest(true);
        waitMs(200);
        check(ball.isEdgeTucked() && ball.isFullscreenTucked() && ball.width() < ball.height(),
              "entering fullscreen video/game automatically morphs primary circle into slim vertical capsule");
        // Passive mouse hover must NOT pop open over fullscreen video/game!
        QPointF fsPt(ball.rect().center());
        QEnterEvent fsHover(fsPt, fsPt, ball.mapToGlobal(fsPt.toPoint()));
        app.sendEvent(&ball, &fsHover);
        check(ball.isEdgeTucked(), "passive hover does not intrude during fullscreen capsule mode");
        ball.dockModel()->setActiveFullscreenForTest(false);
        waitMs(80);
        check(!ball.isEdgeTucked() && ball.width() == ball.height(),
              "exiting fullscreen automatically restores primary circular clock ball");

        // Verify Manual Outward Push toward bezel -> Vertical Capsule, and Tap -> Restore Circle!
        const QPointF pushStartLocal(ball.rect().center());
        const QPointF pushStartGlobal = ball.mapToGlobal(pushStartLocal.toPoint());
        QMouseEvent pDown(QEvent::MouseButtonPress, pushStartLocal, pushStartGlobal,
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &pDown);
        const QPointF pushOutGlobal = pushStartGlobal + QPointF(-20.0, 0.0); // Left edge -> push further left!
        QMouseEvent pOut(QEvent::MouseMove, pushOutGlobal - QPointF(ball.pos()), pushOutGlobal,
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        app.sendEvent(&ball, &pOut);
        QMouseEvent pUp(QEvent::MouseButtonRelease, pushOutGlobal - QPointF(ball.pos()), pushOutGlobal,
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&ball, &pUp);
        waitMs(200);
        check(ball.isEdgeTucked() && ball.isManualTucked() && ball.width() < ball.height(),
              "pushing ball outward toward docked screen bezel morphs into temporary vertical capsule");

        // Tap on manual capsule restores primary circle!
        const QPointF capLocal(ball.rect().center());
        const QPointF capGlobal = ball.mapToGlobal(capLocal.toPoint());
        QMouseEvent tapCapDown(QEvent::MouseButtonPress, capLocal, capGlobal,
                               Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent tapCapUp(QEvent::MouseButtonRelease, capLocal, capGlobal,
                             Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&ball, &tapCapDown);
        app.sendEvent(&ball, &tapCapUp);
        app.processEvents();
        check(!ball.isEdgeTucked() && !ball.isManualTucked() && ball.width() == ball.height(),
              "clicking tucked vertical capsule restores primary circular clock ball");

        // Verify Top & Bottom edge docking (full 4-edge docking!)
        const QPointF topStartLocal(ball.rect().center());
        const QPointF topStartGlobal = ball.mapToGlobal(topStartLocal.toPoint());
        QMouseEvent downTop(QEvent::MouseButtonPress, topStartLocal, topStartGlobal,
                            Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
        app.sendEvent(&ball, &downTop);
        const QPointF topTarget(bounds.center().x(), bounds.top() + 18);
        QMouseEvent dragTop(QEvent::MouseMove, topTarget - QPointF(ball.pos()), topTarget,
                            Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
        app.sendEvent(&ball, &dragTop);
        QMouseEvent dropTop(QEvent::MouseButtonRelease, topTarget - QPointF(ball.pos()), topTarget,
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&ball, &dropTop);
        waitMs(220);
        check(ball.dockSide() == FloatingBall::DockTop && ball.y() == bounds.top(),
              "dropping ball near top edge snaps cleanly to top screen edge");
        // Verify iPad-style dynamic button ordering: Top edge sweeps Left -> Right!
        ball.fanOverlay()->openTapFan();
        ball.fanOverlay()->syncProgress(1.0);
        app.processEvents();
        {
            const auto topSlots = ball.orbitSlotGlobalRects();
            check(topSlots.size() == 5 &&
                      topSlots.first().center().x() < topSlots.last().center().x(),
                  "top-docked ring sweeps dynamically Left -> Right like iPad volume buttons");
        }
        ball.closeFan(true);

        const QPointF botStartLocal(ball.rect().center());
        const QPointF botStartGlobal = ball.mapToGlobal(botStartLocal.toPoint());
        QMouseEvent downBot(QEvent::MouseButtonPress, botStartLocal, botStartGlobal,
                            Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
        app.sendEvent(&ball, &downBot);
        const QPointF botTarget(bounds.center().x(), bounds.bottom() - 18);
        QMouseEvent dragBot(QEvent::MouseMove, botTarget - QPointF(ball.pos()), botTarget,
                            Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
        app.sendEvent(&ball, &dragBot);
        QMouseEvent dropBot(QEvent::MouseButtonRelease, botTarget - QPointF(ball.pos()), botTarget,
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&ball, &dropBot);
        waitMs(220);
        check(ball.dockSide() == FloatingBall::DockBottom &&
                  ball.y() + ball.height() - 1 == bounds.bottom(),
              "dropping ball near bottom edge snaps cleanly to bottom screen edge");
        // Verify iPad-style dynamic button ordering: Bottom edge also sweeps Left -> Right!
        ball.fanOverlay()->openTapFan();
        ball.fanOverlay()->syncProgress(1.0);
        app.processEvents();
        {
            const auto botSlots = ball.orbitSlotGlobalRects();
            check(botSlots.size() == 5 &&
                      botSlots.first().center().x() < botSlots.last().center().x(),
                  "bottom-docked ring also sweeps dynamically Left -> Right");
        }
        ball.closeFan(true);
    }
}
} // namespace TouchUxTest
