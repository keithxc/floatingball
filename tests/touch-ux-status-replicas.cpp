#include "touch-ux-test-support.h"

#include "floatingball.h"

#include <QApplication>
#include <QCloseEvent>
#include <QImage>
#include <QMouseEvent>
#include <QPixmap>

namespace TouchUxTest {
void runStatusReplicaSuite(QApplication &app, FloatingBall &ball, QScreen *screen,
                           const QRect &bounds, char **argv)
{
    // ------------------------------------------------------------------------
    // 7. Primary Circular 24H Two-Line Clock Ball + Transient IME Flash + Status Arcs
    // ------------------------------------------------------------------------
    {
        ball.setStatusOrbMode(true);
        ball.expandFromEdge();
        SystemStatusSnapshot snap;
        snap.brightnessAvailable = true;
        snap.brightnessPercent = 76;
        snap.volumeAvailable = true;
        snap.volumePercent = 62;
        snap.volumeMuted = false;
        snap.batteryPresent = true;
        snap.batteryPercent = 88;
        snap.batteryPluggedIn = true;
        snap.networkConnected = true;
        snap.signalQuality = 85;
        snap.networkText = QStringLiteral("HomeWiFi_5G (85%)");
        snap.inputPresent = true;
        snap.inputLabel = QStringLiteral("双");
        snap.inputDescription = QStringLiteral("双拼");
        snap.micActive = true;
        snap.micUsers = {QStringLiteral("voice-input")};
        snap.cameraActive = true;
        snap.cameraUsers = {QStringLiteral("chrome")};
        snap.unreadNotifications = 0;
        ball.statusMonitor()->setSnapshotForTest(snap);
        app.processEvents();

        const QImage clockBallImg = ball.grab().toImage();
        check(SystemStatusMonitor::isKeyboardKeyCode(29) &&   // KEY_LEFTCTRL
                  SystemStatusMonitor::isKeyboardKeyCode(97) && // KEY_RIGHTCTRL
                  SystemStatusMonitor::isKeyboardKeyCode(42) && // KEY_LEFTSHIFT
                  SystemStatusMonitor::isKeyboardKeyCode(30) && // KEY_A
                  SystemStatusMonitor::isKeyboardKeyCode(57) && // KEY_SPACE
                  !SystemStatusMonitor::isKeyboardKeyCode(0) &&
                  !SystemStatusMonitor::isKeyboardKeyCode(0x110) && // BTN_LEFT
                  !SystemStatusMonitor::isKeyboardKeyCode(0x14a),   // BTN_TOUCH
              "keyboard key filter accepts Ctrl/Shift/letters/Space and ignores mouse/touch buttons");

        ball.statusMonitor()->notifyKeyboardActivity();
        app.processEvents();
        const QImage imeFlashImg = ball.grab().toImage();
        check(ball.activeImeFlashLabel() == QStringLiteral("双") && imeFlashImg != clockBallImg,
              "any keyboard activity (including modifiers like Ctrl) immediately flashes current IME emblem over 24H clock");
        waitMs(900);
        check(ball.activeImeFlashLabel() == QStringLiteral("双"),
              "IME emblem stays visible during the 1.5s inactivity window");
        // Another keypress resets the 1.5s inactivity countdown
        ball.statusMonitor()->notifyKeyboardActivity();
        app.processEvents();
        waitMs(900);
        check(ball.activeImeFlashLabel() == QStringLiteral("双"),
              "subsequent keypress extends the 1.5s IME flash window cleanly");
        waitMs(700);
        check(ball.activeImeFlashLabel().isEmpty(),
              "transient IME flash automatically reverts back to 2-line 24H clock after 1.5s without input");

        const QImage orbNoNotif = ball.grab().toImage();
        snap.unreadNotifications = 2;
        snap.lastNotificationSummary = QStringLiteral("微信 发来新通知");
        ball.statusMonitor()->setSnapshotForTest(snap);
        app.processEvents();

        const QImage orbWithNotif = ball.grab().toImage();
        check(ball.statusOrbMode() && !ball.attentionAnglesRad().isEmpty() &&
                  orbWithNotif != orbNoNotif,
              "Primary Circular Clock Ball renders live status arcs and directional notification dot");
        check(orbWithNotif.save(QString::fromLocal8Bit(argv[1]) + "/duo-status-orb.png"),
              "Primary Circular Clock Ball preview saved outside source");

        ball.clearNotificationDot();
        app.processEvents();
        check(!ball.statusMonitor()->snapshot().hasNotificationDot() && ball.attentionAnglesRad().isEmpty(),
              "clearing unread notifications extinguishes directional radar dot");
    }

    // ------------------------------------------------------------------------
    // 9. Multi-Screen Scheme A: Per-Screen Replica Shares Content, Keeps Own Edge
    // ------------------------------------------------------------------------
    {
        FloatingBall replica(nullptr, screen, &ball);
        replica.show();
        app.processEvents();
        check(!replica.isPrimaryBall() &&
                  replica.statusMonitor() == ball.statusMonitor() &&
                  replica.dockModel() == ball.dockModel() &&
                  replica.quickDeck() == ball.quickDeck() &&
                  replica.clipboardBubble() == ball.clipboardBubble(),
              "replica screen orb shares single SystemStatusMonitor, AppDockModel, QuickDeck, and ClipboardBubble");

        // Changing ringCount from replica propagates back to primary
        replica.setRingCount(4);
        check(ball.ringCount() == 4, "changing ring count on a screen replica updates primary shared state");

        // Dragging replica to a different edge keeps its own independent dockSide
        const QPointF rStartLocal(replica.rect().center());
        const QPointF rStartGlobal = replica.mapToGlobal(rStartLocal.toPoint());
        QMouseEvent rDown(QEvent::MouseButtonPress, rStartLocal, rStartGlobal,
                          Qt::LeftButton, Qt::LeftButton, Qt::AltModifier);
        app.sendEvent(&replica, &rDown);
        const QPointF rTarget(bounds.left() + 14, bounds.center().y());
        QMouseEvent rDrag(QEvent::MouseMove, rTarget - QPointF(replica.pos()), rTarget,
                          Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
        app.sendEvent(&replica, &rDrag);
        QMouseEvent rDrop(QEvent::MouseButtonRelease, rTarget - QPointF(replica.pos()), rTarget,
                          Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        app.sendEvent(&replica, &rDrop);
        waitMs(200);
        check(replica.dockSide() == FloatingBall::DockLeft && ball.dockSide() != FloatingBall::DockLeft,
              "replica screen orb maintains its own independent edge placement without moving primary");

        // Opening fan on replica closes primary's open fan exclusively
        ball.fanOverlay()->openTapFan();
        ball.fanOverlay()->syncProgress(1.0);
        app.processEvents();
        replica.closeOtherFans(&replica);
        check(!ball.isOrbitVisible(), "opening a screen orb fan exclusively closes other screens' open fans");

        // Simulated Wayland output close (QCloseEvent) on replica is ignored (never kills orb)
        QCloseEvent closeEv;
        app.sendEvent(&replica, &closeEv);
        check(!closeEv.isAccepted() && replica.isVisible(),
              "Wayland output closeEvent on replica is ignored and triggers recovery without quitting");

        // Restoring all screen balls brings primary back visibly
        ball.restoreAllScreenBalls();
        app.processEvents();
        check(ball.isVisible(), "restoreAllScreenBalls keeps primary orb visible");
    }
}
} // namespace TouchUxTest
