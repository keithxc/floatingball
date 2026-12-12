#include "floatingball.h"
#include "multiscreen-fixture.h"
#include "screengeometry_p.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QLineF>
#include <QPointer>
#include <QPointingDevice>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QWindow>
#include <private/qeventpoint_p.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <algorithm>

// Only deterministic setup and timer/animation advancement live in the peer.
// Touch events, monitor registration/removal, docking, recovery and fan layout
// all enter the same handlers used by the application.
class MultiScreenTestPeer
{
public:
    static void place(FloatingBall &ball, QScreen *screen, int edge, qreal fraction = 0.5)
    {
        ball.expandFromEdge();
        ball.closeFan(true);
        ball.m_assignedScreen = screen;
        ball.m_currentScreen = screen;
        ball.m_dockSide = edge;
        ball.m_verticalFraction = fraction;
        ball.adaptToScreen();
    }
    static void pickup(FloatingBall &ball)
    {
        ball.m_holdTimer->stop();
        QMetaObject::invokeMethod(ball.m_holdTimer, "timeout", Qt::DirectConnection);
    }
    static void finishMotion(FloatingBall &ball)
    {
        if (ball.m_geometryAnimation)
            ball.m_geometryAnimation->setCurrentTime(ball.m_geometryAnimation->duration());
    }
    static QRect bounds(const FloatingBall &ball) { return ball.m_screenBounds; }
    static void adapt(FloatingBall &ball) { ball.adaptToScreen(); }
};

namespace {
int checks = 0;
void check(bool ok, const char *message)
{
    ++checks;
    if (!ok) {
        std::fprintf(stderr, "FAIL %d: %s\n", checks, message);
        std::exit(1);
    }
}
void settle(int milliseconds = 0)
{
    if (milliseconds) {
        QEventLoop loop;
        QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
        loop.exec();
    }
    QCoreApplication::processEvents();
}
bool near(qreal a, qreal b) { return qAbs(a - b) < 0.01; }

void checkScreen(SimulatedScreen *output, QRect geometry, QRect workArea, qreal dpr)
{
    QScreen *screen = output->screen();
    if (screen->geometry() != geometry || screen->availableGeometry() != workArea)
        qWarning() << screen->name() << "geometry" << screen->geometry()
                   << "work area" << screen->availableGeometry()
                   << "expected" << geometry << workArea;
    check(screen->geometry() == geometry, "QScreen has the exact expected logical geometry");
    check(screen->availableGeometry() == workArea, "QScreen has the exact expected logical work area");
    check(near(screen->devicePixelRatio(), dpr), "QScreen retains the expected backing scale");
}

// Fixed input matrices and a fixed generator seed make failures reproducible.
void geometryProperties()
{
    const int maximum = std::numeric_limits<int>::max();
    const int minimum = std::numeric_limits<int>::min();
    const QList<QRect> boundsList{
        QRect(-2400, -1568, 1920, 1048), QRect(0, -1576, 1280, 776),
        QRect(2000, -1376, 1024, 616), QRect(-1, -1, 1, 1), QRect(0, 0, 0, 0),
        QRect(minimum + 1, minimum + 1, 640, 480),
        QRect(QPoint(maximum - 639, maximum - 479), QPoint(maximum, maximum))};
    quint32 seed = 0x6d697865;
    const auto next = [&seed] { seed = seed * 1664525u + 1013904223u; return seed; };
    for (const QRect &bounds : boundsList) {
        for (int extent : {0, 1, 32, 44, 80, 4096, maximum}) {
            const QSize size(extent, extent);
            for (int i = 0; i < 24; ++i) {
                // Map unsigned values through a wide signed type, without an
                // implementation-defined unsigned-to-signed conversion.
                const int x = int(qint64(next()) + minimum);
                const int y = int(qint64(next()) + minimum);
                const QPoint point(x, y);
                const QPoint result = ScreenGeometry::clamp(point, size, bounds);
                const auto expected = [](int p, int start, int length, int extent) {
                    const qint64 high = std::min<qint64>(std::numeric_limits<int>::max(),
                        qint64(start) + std::max<qint64>(0, qint64(length) - extent));
                    return int(std::clamp<qint64>(p, start, high));
                };
                check(result == QPoint(expected(point.x(), bounds.x(), bounds.width(), extent),
                                       expected(point.y(), bounds.y(), bounds.height(), extent)),
                      "mixed-DPI logical clamps match the wide-integer oracle");
                check(ScreenGeometry::clamp(result, size, bounds) == result, "clamping is idempotent");
                if (extent > 0 && extent <= bounds.width() && extent <= bounds.height())
                    check(bounds.contains(QRect(result, QPoint(int(qint64(result.x()) + extent - 1),
                        int(qint64(result.y()) + extent - 1)))), "fitting clamped sizes stay inside work area");
            }
            const auto span = ScreenGeometry::span(bounds.x(), bounds.width(), extent);
            check(span.first <= span.second && span.first >= bounds.x(), "docking span is ordered");
            if (extent <= bounds.width())
                check(qint64(span.second) + extent <= qint64(bounds.x()) + bounds.width(),
                      "docking padding never crosses the logical boundary");
        }
        int previous = 0;
        for (qreal preferred : {qreal(0), qreal(1), qreal(44), qreal(80), qreal(1e20),
                                std::numeric_limits<qreal>::max()}) {
            for (qreal factor : {qreal(0.6), qreal(1), qreal(1.5), qreal(4)}) {
                const int value = ScreenGeometry::diameter(preferred, factor, bounds);
                const int limit = std::max(1, std::min(bounds.width(), bounds.height()));
                check(value >= std::min(FloatingBall::kMinDiameter, limit) && value <= limit,
                      "extreme finite diameter and scale stay bounded before rounding");
            }
            const int value = ScreenGeometry::diameter(preferred, 1, bounds);
            check(value >= previous, "diameter is monotone in preferred size");
            previous = value;
        }
    }
    check(ScreenGeometry::span(maximum - 2, 100, 1) == qMakePair(maximum, maximum),
          "span endpoints saturate without signed overflow");
    for (const QSize size : {QSize(0, 0), QSize(1, 1), QSize(768, 480),
                             QSize(1280, 800), QSize(maximum, maximum)}) {
        const qreal value = ScreenGeometry::scale(size);
        check(value >= 0.6 && value <= 1, "logical screen scale stays within its contract");
    }
    check(ScreenGeometry::diameter(80, 0.6, QRect(0, 0, 640, 480)) == 48
              && ScreenGeometry::diameter(80, 1, QRect(0, 0, 1280, 800)) == 80,
          "ordinary logical diameters preserve existing behavior");
}

class Finger
{
public:
    Finger() : device("mixed-dpi-finger", 717, QInputDevice::DeviceType::TouchScreen,
                      QPointingDevice::PointerType::Finger, QInputDevice::Capability::Position,
                      1, 0) {}
    void send(FloatingBall &ball, QEvent::Type type, QPointF global, int id = 7)
    {
        const QEventPoint::State state = type == QEvent::TouchBegin ? QEventPoint::State::Pressed
            : type == QEvent::TouchEnd ? QEventPoint::State::Released : QEventPoint::State::Updated;
        const QPointF local = global - QPointF(ball.pos());
        QEventPoint point(id, state, local, global);
        QMutableEventPoint::setPosition(point, local);
        QTouchEvent event(type, &device, Qt::NoModifier, {point});
        QCoreApplication::sendEvent(&ball, &event);
    }
    void begin(FloatingBall &ball)
    {
        send(ball, QEvent::TouchBegin, ball.anchorCenterGlobal());
        check(ball.gestureMode() == FloatingBall::GesturePressed, "real touch begin enters pressed state");
        MultiScreenTestPeer::pickup(ball);
        check(ball.gestureMode() == FloatingBall::GestureMoveBall, "production hold timeout picks up touch drag");
    }
    void drop(FloatingBall &ball, QPointF at)
    {
        send(ball, QEvent::TouchEnd, at);
        MultiScreenTestPeer::finishMotion(ball);
        check(ball.gestureMode() == FloatingBall::GestureIdle, "touch release ends drag");
    }
    void cancel(FloatingBall &ball)
    {
        QTouchEvent event(QEvent::TouchCancel, &device);
        QCoreApplication::sendEvent(&ball, &event);
        check(ball.gestureMode() == FloatingBall::GestureIdle, "touch cancel clears drag state");
    }
    QPointingDevice device;
};

void checkEdge(const FloatingBall &ball, const QRect &b, int edge)
{
    check(b.contains(ball.geometry()), "docked ball stays inside its own work area");
    check(ball.dockSide() == edge, "nearest of four edges selected");
    const QRect g = ball.geometry();
    check(edge == FloatingBall::DockLeft ? g.left() == b.left()
          : edge == FloatingBall::DockRight ? g.right() == b.right()
          : edge == FloatingBall::DockTop ? g.top() == b.top() : g.bottom() == b.bottom(),
          "docked edge is flush in logical coordinates");
}
QPoint edgePoint(const QRect &b, int edge)
{
    if (edge == FloatingBall::DockLeft) return {b.left() + 4, b.center().y()};
    if (edge == FloatingBall::DockRight) return {b.right() - 4, b.center().y()};
    if (edge == FloatingBall::DockTop) return {b.center().x(), b.top() + 4};
    return {b.center().x(), b.bottom() - 4};
}
void checkFan(FloatingBall &ball, QScreen *screen, bool drilled = false)
{
    auto *fan = ball.fanOverlay();
    check(fan->geometry() == screen->geometry(), "fan overlay uses target QScreen logical geometry");
    const auto items = fan->slotsData();
    check(!items.isEmpty(), "production fan produced actionable items");
    const QRectF safe(screen->availableGeometry());
    for (int i = 0; i < items.size(); ++i) {
        const auto &slot = items[i];
        check(safe.contains(slot.rectGlobal), "every fan slot is clamped inside target work area");
        check(fan->hitSlotAtGlobal(slot.centerGlobal, false) == i,
              "global hit testing agrees with rendered slot on negative and scaled origins");
        if (!drilled) {
            for (int j = 0; j < i; ++j) {
                const qreal distance = QLineF(slot.centerGlobal, items[j].centerGlobal).length();
                check(distance + 0.1 >= (slot.rectGlobal.width() + items[j].rectGlobal.width()) * 0.5,
                      "root fan clamps preserve separate hit targets");
            }
        }
    }
}

void dockingAndFans(FloatingBall &ball, const QList<QScreen *> &screens)
{
    Finger finger;
    const QList<int> edges = {FloatingBall::DockLeft, FloatingBall::DockRight,
                             FloatingBall::DockTop, FloatingBall::DockBottom};
    for (QScreen *screen : screens) {
        const QRect b = screen->availableGeometry();
        for (int edge : edges) {
            MultiScreenTestPeer::place(ball, screen, FloatingBall::DockRight);
            finger.begin(ball);
            finger.send(ball, QEvent::TouchUpdate, edgePoint(b, edge));
            finger.drop(ball, edgePoint(b, edge));
            checkEdge(ball, b, edge);
            ball.fanOverlay()->openTapFan();
            ball.fanOverlay()->syncProgress(1);
            checkFan(ball, screen);
            ball.fanOverlay()->drillInto("control", "Controls", QColor("#88ccff"), edgePoint(b, edge));
            checkFan(ball, screen, true);
            ball.closeFan(true);
            const QPointF start = ball.anchorCenterGlobal();
            const QPointF inward = edge == FloatingBall::DockLeft ? QPointF(24, 0)
                : edge == FloatingBall::DockRight ? QPointF(-24, 0)
                : edge == FloatingBall::DockTop ? QPointF(0, 24) : QPointF(0, -24);
            finger.send(ball, QEvent::TouchBegin, start);
            finger.send(ball, QEvent::TouchUpdate, start + inward);
            check(ball.gestureMode() == FloatingBall::GestureFlickFan, "inward touch pull opens fan on every edge");
            checkFan(ball, screen);
            finger.cancel(ball);
            ball.tuckToEdgeCapsule(true, false);
            check(ball.isEdgeTucked() && b.contains(ball.geometry()), "capsule stays inside each of four screen edges");
            const QRect capsule = ball.geometry();
            MultiScreenTestPeer::adapt(ball);
            check(ball.isEdgeTucked() && ball.geometry() == capsule,
                  "geometry adaptation preserves manually tucked state when auto-hide is disabled");
            ball.expandFromEdge();
            checkEdge(ball, b, edge);
        }
        // Corners exercise the root quadrant shift and drill hub clamp.
        for (const QPoint &corner : {b.topLeft(), b.topRight(), b.bottomLeft(), b.bottomRight()}) {
            const int edge = corner.x() == b.left() ? FloatingBall::DockLeft : FloatingBall::DockRight;
            MultiScreenTestPeer::place(ball, screen, edge, corner.y() == b.top() ? 0.0 : 1.0);
            ball.fanOverlay()->openTapFan();
            ball.fanOverlay()->syncProgress(1);
            checkFan(ball, screen);
            ball.fanOverlay()->drillInto("control", "Controls", QColor("#88ccff"), corner);
            checkFan(ball, screen, true);
            ball.closeFan(true);
        }
    }
}

void windowFans(FloatingBall &ball, const QList<QScreen *> &screens)
{
    QList<DockAppEntry> windows;
    for (int i = 0; i < 24; ++i) {
        DockAppEntry window;
        window.id = QStringLiteral("fixture-app-%1").arg(i % 3);
        window.appKey = window.id;
        window.name = window.id;
        window.windowId = QStringLiteral("fixture-window-%1").arg(i);
        window.caption = window.windowId;
        window.running = true;
        windows.append(window);
    }
    ball.setDockModeEnabled(true);
    ball.dockModel()->setOpenWindowsForTest(windows);
    for (QScreen *screen : screens) {
        for (int edge : {FloatingBall::DockLeft, FloatingBall::DockRight,
                         FloatingBall::DockTop, FloatingBall::DockBottom}) {
            MultiScreenTestPeer::place(ball, screen, edge);
            ball.fanOverlay()->openTapFan();
            ball.fanOverlay()->syncProgress(1);
            checkFan(ball, screen);
            int visibleWindows = 0;
            for (const auto &slot : ball.fanOverlay()->slotsData())
                if (slot.kind == RadialSlotItem::AppSlot) ++visibleWindows;
            check(visibleWindows == windows.size(), "mixed-DPI outer rings expose every fixture window");
            check(ball.fanOverlay()->activeRingCount() > 1, "outer rings use production multi-ring layout");
            ball.closeFan(true);
        }
    }
    ball.dockModel()->setOpenWindowsForTest({});
    ball.setDockModeEnabled(false);
}

void handoff(FloatingBall &ball, QScreen *source, QScreen *target, const QPoint &gap)
{
    ball.setMultiScreenEnabled(false);
    MultiScreenTestPeer::place(ball, source, FloatingBall::DockRight);
    Finger finger;
    finger.begin(ball);
    const int sourceDiameter = ball.width();
    finger.send(ball, QEvent::TouchUpdate, gap);
    check(ball.assignedScreen() == source, "virtual desktop gap retains last live screen");
    check(source->availableGeometry().contains(ball.geometry()), "gap drag clamps to source work area");
    const QPointF destination = target->availableGeometry().center();
    finger.send(ball, QEvent::TouchUpdate, destination);
    check(ball.assignedScreen() == target, "touch drag hands single orb to destination monitor");
    check(ball.windowHandle()->screen() == target, "native window screen follows touch handoff for correct backing-store DPR");
    check(MultiScreenTestPeer::bounds(ball) == target->availableGeometry(), "handoff updates production work area");
    const qreal expectedScale = qBound(0.6, qMin(target->geometry().width() / 1280.0,
                                               target->geometry().height() / 800.0), 1.0);
    check(near(ball.screenScale(), expectedScale), "handoff uses target logical size, without multiplying DPR");
    const int expectedDiameter = qMax(44, qRound(80 * expectedScale));
    check(ball.width() == expectedDiameter, "target logical size rescales diameter during active drag");
    check(QLineF(ball.anchorCenterGlobal(), destination).length() < 2,
          "handoff preserves finger anchor while diameter changes");
    MultiScreenTestPeer::adapt(ball);
    check(ball.gestureMode() == FloatingBall::GestureMoveBall &&
          QLineF(ball.anchorCenterGlobal(), destination).length() < 2,
          "screen-change adaptation cannot snap away an active touch drag");
    // A stale/unrelated touch ID must not move the captured finger's ball.
    const QRect before = ball.geometry();
    finger.send(ball, QEvent::TouchUpdate, source->geometry().center(), 99);
    check(ball.geometry() == before, "unrelated touch point cannot steal drag");
    finger.drop(ball, edgePoint(target->availableGeometry(), FloatingBall::DockTop));
    checkEdge(ball, target->availableGeometry(), FloatingBall::DockTop);
    ball.fanOverlay()->openTapFan();
    ball.fanOverlay()->syncProgress(1);
    checkFan(ball, target);
    ball.closeFan(true);
    finger.begin(ball);
    finger.send(ball, QEvent::TouchUpdate, source->availableGeometry().center());
    check(ball.width() == sourceDiameter, "reverse handoff restores source diameter without cumulative scale drift");
    finger.cancel(ball);
    check(!ball.isOrbitVisible(), "cancel after handoff leaves fan closed");
}

void replicas(FloatingBall &ball, QScreen *source, QScreen *target)
{
    MultiScreenTestPeer::place(ball, source, FloatingBall::DockRight);
    ball.setMultiScreenEnabled(true);
    ball.syncScreenReplicas();
    check(ball.replicaBalls().size() == QGuiApplication::screens().size() - 1,
          "one actual replica exists for every other real QScreen");
    FloatingBall *replica = nullptr;
    for (FloatingBall *candidate : ball.replicaBalls())
        if (candidate->assignedScreen() == target) replica = candidate;
    check(replica != nullptr, "target monitor has independent replica");
    check(replica->dockModel() == ball.dockModel() && replica->statusMonitor() == ball.statusMonitor(),
          "replicas share content models");
    const QRect replicaBefore = replica->geometry();
    Finger finger;
    finger.begin(ball);
    finger.send(ball, QEvent::TouchUpdate, target->availableGeometry().center());
    check(ball.assignedScreen() == source && source->availableGeometry().contains(ball.geometry()),
          "per-screen replica mode clamps a primary drag to assigned screen");
    check(replica->geometry() == replicaBefore, "primary drag leaves target replica placement independent");
    finger.drop(ball, edgePoint(source->availableGeometry(), FloatingBall::DockBottom));
    const QRect primaryBefore = ball.geometry();
    finger.begin(*replica);
    finger.send(*replica, QEvent::TouchUpdate, source->availableGeometry().center());
    check(replica->assignedScreen() == target && target->availableGeometry().contains(replica->geometry()),
          "replica drag also stays pinned to its own monitor");
    finger.drop(*replica, edgePoint(target->availableGeometry(), FloatingBall::DockLeft));
    check(ball.geometry() == primaryBefore, "replica drag does not move primary");
    checkEdge(*replica, target->availableGeometry(), FloatingBall::DockLeft);
    replica->fanOverlay()->openTapFan();
    replica->fanOverlay()->syncProgress(1);
    checkFan(*replica, target);
    replica->closeFan(true);
}

void adjacentSeam(FloatingBall &ball, SimulatedScreen *left, QScreen *right)
{
    // Move the 1x display flush against the 2x display. Its smaller logical
    // work area gives the orb a 64 DIP diameter on the left and 80 on the right.
    left->change(QRect(-1024, -1600, 1024, 640), 32);
    settle(480);
    checkScreen(left, QRect(-1024, -1600, 1024, 640), QRect(-1024, -1568, 1024, 608), 1);
    QScreen *first = left->screen();
    const int seam = right->geometry().left();
    check(first->geometry().right() + 1 == seam, "adjacent displays share a gapless logical seam");
    check(near(first->devicePixelRatio(), 1) && near(right->devicePixelRatio(), 2),
          "adjacent outputs expose different backing scales");
    const int y = (qMax(first->availableGeometry().top(), right->availableGeometry().top()) +
                   qMin(first->availableGeometry().bottom(), right->availableGeometry().bottom())) / 2;
    MultiScreenTestPeer::place(ball, first, FloatingBall::DockRight);
    const QList<int> offsets{-96, -64, -32, -8, -2, -1, 0, 1, 2, 8, 32, 64, 96};
    Finger finger;
    for (bool landRight : {true, false}) {
        finger.begin(ball);
        QPoint point;
        for (int sweep = 0; sweep < 3; ++sweep) {
            const bool toRight = (sweep % 2 == 0) == landRight;
            for (int i = 0; i < offsets.size(); ++i) {
                const int offset = offsets.at(toRight ? i : offsets.size() - 1 - i);
                point = QPoint(seam + offset, y);
                QScreen *expected = offset < 0 ? first : right;
                const QRect bounds = expected->availableGeometry();
                const int diameter = offset < 0 ? 64 : 80;
                finger.send(ball, QEvent::TouchUpdate, point);
                check(ball.gestureMode() == FloatingBall::GestureMoveBall &&
                          ball.assignedScreen() == expected && ball.windowHandle()->screen() == expected,
                      "the captured finger selects the monitor on each side of the seam");
                check(ball.size() == QSize(diameter, diameter) && MultiScreenTestPeer::bounds(ball) == bounds &&
                          bounds.contains(ball.geometry()), "seam drag retains the destination size and work area");
                const int centerX = qBound(bounds.left() + diameter / 2, point.x(),
                                           bounds.right() + 1 - diameter / 2);
                check(QLineF(ball.anchorCenterGlobal(), QPoint(centerX, y)).length() <= 1,
                      "drag center follows the finger until the orb touches the bezel");
            }
        }
        finger.drop(ball, point);
        checkEdge(ball, (landRight ? right : first)->availableGeometry(),
                  landRight ? FloatingBall::DockLeft : FloatingBall::DockRight);
    }
    left->change(QRect(-2400, -1600, 1920, 1080), 32);
    settle(480);
    checkScreen(left, QRect(-2400, -1600, 1920, 1080), QRect(-2400, -1568, 1920, 1048), 1);
}

void topology(FloatingBall &ball, MultiScreenFixture &fixture, SimulatedScreen *left,
              SimulatedScreen *retina, SimulatedScreen *fractional, const QPoint &gap)
{
    handoff(ball, left->screen(), fractional->screen(), gap);
    handoff(ball, fractional->screen(), retina->screen(), QPoint(1500, -1000));
    adjacentSeam(ball, left, retina->screen());
    replicas(ball, left->screen(), retina->screen());

    QPointer<FloatingBall> disconnectedReplica;
    for (FloatingBall *r : ball.replicaBalls())
        if (r->assignedScreen() == fractional->screen()) disconnectedReplica = r;
    check(disconnectedReplica, "disconnect target starts with real replica");
    fixture.remove(fractional);
    settle(480);
    check(disconnectedReplica.isNull(), "screenRemoved destroys only disconnected replica");
    check(ball.assignedScreen() == left->screen(), "disconnecting secondary preserves primary assignment");
    check(ball.replicaBalls().size() == QGuiApplication::screens().size() - 1, "replica count recovers after removal");

    ball.setMultiScreenEnabled(false);
    MultiScreenTestPeer::place(ball, left->screen(), FloatingBall::DockRight);
    Finger finger;
    finger.begin(ball);
    fixture.remove(left);
    settle(480);
    check(ball.assignedScreen() && QGuiApplication::screens().contains(ball.assignedScreen()),
          "disconnect during touch drag selects a live QScreen");
    check(MultiScreenTestPeer::bounds(ball).contains(ball.geometry()), "disconnect drag remains inside surviving work area");
    check(ball.gestureMode() == FloatingBall::GestureMoveBall, "output recovery preserves active touch capture");
    finger.drop(ball, edgePoint(ball.assignedScreen()->availableGeometry(), FloatingBall::DockRight));
    checkEdge(ball, ball.assignedScreen()->availableGeometry(), FloatingBall::DockRight);

    MultiScreenTestPeer::place(ball, retina->screen(), FloatingBall::DockBottom);
    ball.tuckToEdgeCapsule(true, false);
    retina->change(QRect(0, -1600, 1600, 1200), 64);
    settle(480);
    checkScreen(retina, QRect(0, -1600, 800, 600), QRect(0, -1568, 800, 568), 2);
    check(ball.isEdgeTucked(), "work-area/DPI layout update preserves manual capsule");
    check(retina->screen()->availableGeometry().contains(ball.geometry()), "capsule refits after physical resolution change");
    ball.expandFromEdge();
    checkEdge(ball, retina->screen()->availableGeometry(), FloatingBall::DockBottom);
    // Tiny transient output used during reconnect must not invert qBound.
    retina->change(QRect(0, -1600, 64, 64), 0);
    settle(480);
    checkScreen(retina, QRect(0, -1600, 32, 32), QRect(0, -1600, 32, 32), 2);
    check(retina->screen()->availableGeometry().contains(ball.geometry()), "tiny transient work area bounds diameter and docking padding");
    retina->change(QRect(0, -1600, 2560, 1600), 48);
    settle(480);
    checkScreen(retina, QRect(0, -1600, 1280, 800), QRect(0, -1576, 1280, 776), 2);
    QCloseEvent closed;
    QCoreApplication::sendEvent(&ball, &closed);
    check(!closed.isAccepted(), "compositor output-close cannot terminate the orb");
    settle(480);
    check(ball.isVisible(), "output-close recovery remaps visible orb");
    auto *reconnected = fixture.add("DPR-1.5-right", QRect(2000, -1400, 1536, 960), 1.5, 36);
    ball.setMultiScreenEnabled(true);
    settle(480);
    check(ball.replicaBalls().size() == QGuiApplication::screens().size() - 1, "reconnection creates exactly one replica per output");
    check(reconnected->screen()->devicePixelRatio() == 1.5, "reconnected screen retains fractional DPR");
}
} // namespace

int main(int argc, char **argv)
{
    // CTest also sets these. Force deterministic scaling even on a Retina host.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_SCALE_FACTOR", "1");
    qputenv("QT_SCREEN_SCALE_FACTORS", "");
    qunsetenv("QT_FONT_DPI");
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc, argv);
    std::printf("Qt headers: %s; runtime: %s\n", QT_VERSION_STR, qVersion());
    app.setQuitOnLastWindowClosed(false);
    check(argc == 3 && QDir::isAbsolutePath(QString::fromLocal8Bit(argv[1])), "external test output directory required");
    const QByteArray mode(argv[2]);
    check(mode == "layout" || mode == "topology", "expected layout or topology mode");
    QDir().mkpath(QString::fromLocal8Bit(argv[1]));
    QTemporaryDir temporary(QString::fromLocal8Bit(argv[1]) + "/mixed-dpi-XXXXXX");
    check(temporary.isValid(), "isolated settings directory created");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, "FloatingBall", "FloatingBall");
        settings.setValue("ball/ringLayoutVersion", 4);
        settings.setValue("ball/dockModeEnabled", false);
        settings.setValue("ball/statusOrbMode", false);
        settings.setValue("ball/autoTuckFullscreen", false);
        settings.setValue("ball/diameter", 80);
        settings.sync();
    }
    geometryProperties();
    MultiScreenFixture fixture;
    auto *left = fixture.add("DPR-1-left", QRect(-2400, -1600, 1920, 1080), 1, 32);
    auto *retina = fixture.add("DPR-2-retina", QRect(0, -1600, 2560, 1600), 2, 48);
    auto *fractional = fixture.add("DPR-1.5-right", QRect(2000, -1400, 1536, 960), 1.5, 36);
    settle();
    checkScreen(left, QRect(-2400, -1600, 1920, 1080), QRect(-2400, -1568, 1920, 1048), 1);
    checkScreen(retina, QRect(0, -1600, 1280, 800), QRect(0, -1576, 1280, 776), 2);
    checkScreen(fractional, QRect(2000, -1400, 1024, 640), QRect(2000, -1376, 1024, 616), 1.5);
    const QPoint gap(-250, -1000);
    check(QGuiApplication::screenAt(gap) == nullptr, "fixture contains real Qt virtual-desktop gap");
    {
        FloatingBall ball(nullptr, left->screen());
        ball.show();
        ball.dockModel()->setOpenWindowsForTest({});
        settle();
        ball.setMultiScreenEnabled(false);
        if (mode == "layout") {
            const QList<QScreen *> screens{left->screen(), retina->screen(), fractional->screen()};
            dockingAndFans(ball, screens);
            windowFans(ball, screens);
        } else {
            topology(ball, fixture, left, retina, fractional, gap);
        }
        ball.hide();
    }
    std::printf("PASS: %d mixed-DPI %s checks\n", checks, mode.constData());
    return 0;
}
