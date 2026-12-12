#include "floatingball.h"
#include "motionpreferences.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLineF>
#include <QProxyStyle>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>

// Reuse the existing narrow friend seam; never synthesize outputs or execute
// actions. Animation clocks are advanced directly, without wall-clock sleeps.
class MultiScreenTestPeer
{
public:
    static void openFan(FloatingBall &ball)
    {
        ball.m_fanOverlay->openTapFan();
        ball.animateFanTo(true); // No native outside-click monitor in this fixture.
    }
    static void finishFan(FloatingBall &ball)
    {
        if (ball.m_orbitAnimation)
            ball.m_orbitAnimation->setCurrentTime(ball.m_orbitAnimation->duration());
    }
    static bool fanRunning(const FloatingBall &ball)
    {
        return ball.m_orbitAnimation && ball.m_orbitAnimation->state() == QAbstractAnimation::Running;
    }
    static void place(FloatingBall &ball, const QRect &target) { ball.applyGeometry(target, true); }
    static bool geometryRunning(const FloatingBall &ball)
    {
        return ball.m_geometryAnimation->state() == QAbstractAnimation::Running;
    }
    static void fade(FloatingBall &ball, qreal target) { ball.animateBallOpacity(target, 420); }
    static bool opacityRunning(const FloatingBall &ball)
    {
        return ball.m_opacityAnimation->state() == QAbstractAnimation::Running;
    }
    static qreal opacity(const FloatingBall &ball) { return ball.m_ballOpacity; }
    static void pickup(FloatingBall &ball)
    {
        ball.m_pickupAnimation->setStartValue(1.0);
        ball.m_pickupAnimation->setEndValue(0.0);
        ball.m_pickupAnimation->start();
    }
    static bool pickupStopped(const FloatingBall &ball)
    {
        return ball.m_pickupAnimation->state() == QAbstractAnimation::Stopped && ball.m_pickupPulse == 0.0;
    }
    static void hold(FloatingBall &ball)
    {
        ball.beginPointerInteraction(ball.anchorCenterGlobal(), Qt::NoModifier);
    }
    static bool holdPending(const FloatingBall &ball)
    {
        return ball.m_holdTimer->isActive() && ball.m_holdTimer->interval() == 380
            && ball.gestureMode() == FloatingBall::GesturePressed;
    }
    static void aim(FloatingBall &ball)
    {
        ball.m_gestureMode = FloatingBall::GestureCrosshairAim;
        ball.m_lastGlobalPos = ball.anchorCenterGlobal() + QPointF(-100, 0);
        ball.m_fanOverlay->enterCrosshairAim(ball.m_lastGlobalPos, 0.0);
        ball.startCrosshairDwell(ball.m_lastGlobalPos);
    }
    static void advanceDwell(FloatingBall &ball, int time) { ball.m_dwellAnimation->setCurrentTime(time); }
    static bool dwellPending(const FloatingBall &ball)
    {
        return ball.m_dwellAnimation->state() == QAbstractAnimation::Running
            && ball.m_dwellAnimation->duration() == 320 && ball.m_dwellAnimation->currentTime() == 160
            && qAbs(ball.m_dwellProgress - 0.5) < 0.01;
    }
    static void cancel(FloatingBall &ball) { ball.cancelPointerInteraction(); }
};

namespace {
int failures = 0;
void check(bool ok, const char *message)
{
    if (!ok) {
        QTextStream(stderr) << "FAIL: " << message << '\n';
        ++failures;
    }
}

class MotionStyle final : public QProxyStyle
{
public:
    MotionStyle() : QProxyStyle(QStringLiteral("Fusion")) {}
    bool animate = true;
    int styleHint(StyleHint hint, const QStyleOption *option = nullptr,
                  const QWidget *widget = nullptr, QStyleHintReturn *data = nullptr) const override
    {
        if (hint == SH_Widget_Animate) return animate;
        if (hint == SH_Widget_Animation_Duration) return animate ? 150 : 0;
        return QProxyStyle::styleHint(hint, option, widget, data);
    }
    void notify()
    {
        QEvent event(QEvent::StyleChange);
        QApplication::sendEvent(qApp, &event);
    }
};

void preferenceChecks(QSettings &settings, MotionStyle &style)
{
    const auto key = QStringLiteral("accessibility/motion");
    check(!MotionPreferences::reduced(), "stored full preference overrides system");
    QObject observer;
    int changes = 0;
    QObject::connect(MotionPreferences::instance(), &MotionPreferences::changed,
                     &observer, [&] { ++changes; });
    MotionPreferences::setPreview(QStringLiteral("reduced"));
    check(MotionPreferences::reduced() && changes == 1, "reduced preview applies synchronously");
    MotionPreferences::setPreview(QStringLiteral("reduced"));
    check(changes == 1, "unchanged effective preference does not emit repeatedly");
    check(settings.value(key).toString() == QLatin1String("full"), "preview never persists");
    MotionPreferences::clearPreview();
    check(!MotionPreferences::reduced(), "Cancel restores saved full preference");

    settings.setValue(key, QStringLiteral("reduced"));
    settings.sync();
    for (int frame = 0; frame < 100; ++frame)
        check(!MotionPreferences::reduced(), "frame reads use cached saved value");
    MotionPreferences::clearPreview();
    check(MotionPreferences::reduced(), "Save/clear refreshes persisted setting");
    MotionPreferences::setPreview(QStringLiteral("full"));
    check(!MotionPreferences::reduced(), "full preview overrides saved reduced preference");
    MotionPreferences::clearPreview();
    check(MotionPreferences::reduced(), "Cancel restores saved reduced preference");

    style.animate = false;
    style.notify();
    MotionPreferences::setPreview(QStringLiteral("system"));
    check(MotionPreferences::reduced(), "system preview honors disabled style animations offscreen");
    style.animate = true;
    style.notify();
    check(!MotionPreferences::reduced(), "system hint changes resolve immediately");
    MotionPreferences::setPreview(QStringLiteral("invalid"));
    check(!MotionPreferences::reduced(), "invalid preview safely normalizes to system");
    style.animate = false;
    style.notify();
    check(MotionPreferences::reduced(), "invalid preview follows system rather than forcing full");
    settings.setValue(key, QStringLiteral("invalid"));
    MotionPreferences::clearPreview();
    check(MotionPreferences::reduced(), "invalid saved preference follows system");
    settings.remove(key);
    MotionPreferences::clearPreview();
    check(MotionPreferences::reduced(), "missing saved preference follows system");

    settings.setValue(key, QStringLiteral("full"));
    MotionPreferences::clearPreview();
    check(!MotionPreferences::reduced(), "explicit full wins over reduced system hint");
    QWidget host;
    auto *picker = MotionPreferences::createPicker(&host);
    check(picker->count() == 3 && picker->itemData(0).toString() == QLatin1String("system")
              && picker->itemData(1).toString() == QLatin1String("reduced")
              && picker->itemData(2).toString() == QLatin1String("full"),
          "picker has stable untranslated data tokens");
    check(picker->currentData().toString() == QLatin1String("full"), "picker initially selects saved token");
    check(!picker->accessibleName().isEmpty() && !picker->accessibleDescription().isEmpty(),
          "picker has explicit localized accessible name and explanation");
    QFont larger = picker->font();
    larger.setPointSizeF(qMax(12.0, larger.pointSizeF()) * 1.5);
    const int oldHeight = picker->minimumHeight();
    picker->setFont(larger);
    QApplication::processEvents();
    check(picker->minimumHeight() > oldHeight, "AdaptiveUi reacts to larger fonts");
    picker->setCurrentIndex(1);
    check(settings.value(key).toString() == QLatin1String("full"), "picker creation/selection never writes settings");
    style.animate = true;
    style.notify();
}

bool finalSlots(const RadialFanOverlay &fan)
{
    if (fan.slotsData().isEmpty()) return false;
    for (const auto &slot : fan.slotsData()) {
        if (QLineF(slot.centerGlobal, slot.finalCenterGlobal).length() > 0.01) return false;
    }
    return true;
}

QImage render(QWidget &widget)
{
    QImage result(widget.size(), QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    widget.render(&result);
    return result;
}

void surfaceChecks()
{
    FloatingBall ball;
    QList<DockAppEntry> windows;
    for (int index = 0; index < 24; ++index) {
        DockAppEntry entry;
        entry.id = QStringLiteral("motion-fixture-%1").arg(index);
        entry.windowId = entry.id;
        entry.appKey = QStringLiteral("fixture");
        entry.name = entry.id;
        entry.running = true;
        windows.append(entry);
    }
    ball.dockModel()->setOpenWindowsForTest(windows);
    MotionPreferences::setPreview(QStringLiteral("full"));
    MultiScreenTestPeer::openFan(ball);
    check(MultiScreenTestPeer::fanRunning(ball), "full mode retains fan animation");
    MotionPreferences::setPreview(QStringLiteral("reduced"));
    auto *fan = ball.fanOverlay();
    check(!MultiScreenTestPeer::fanRunning(ball) && finalSlots(*fan),
          "preview finishes root and outer-ring expansion immediately");
    const auto slotRects = fan->allSlotGlobalRects();
    check(fan->activeRingCount() > 1, "fixture covers delayed outer rings");
    fan->syncProgress(0.2);
    const auto earlyPaint = render(*fan);
    fan->syncProgress(0.8);
    check(fan->allSlotGlobalRects() == slotRects && finalSlots(*fan), "reduced layout ignores decorative progress");
    check(render(*fan) == earlyPaint, "reduced paint ignores decorative reveal progress");
    check(fan->hitSlotAtGlobal(fan->slotsData().first().centerGlobal, false) >= 0,
          "reduced fan retains hit testing at final slot positions");

    fan->drillInto(QStringLiteral("tools"), QStringLiteral("Tools"), QColor("#86e0b8"),
                   fan->slotsData().first().centerGlobal);
    check(fan->isDrilled() && !fan->slotsData().isEmpty(), "reduced fan keeps drill navigation");
    fan->popDrill();
    check(!fan->isDrilled(), "reduced fan keeps back navigation");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(fan, &escape);
    check(!fan->isVisible() && fan->overlayMode() == RadialFanOverlay::HiddenMode && !ball.isOrbitVisible(),
          "Escape completes reduced dismissal synchronously");

    MotionPreferences::setPreview(QStringLiteral("full"));
    MultiScreenTestPeer::openFan(ball);
    MultiScreenTestPeer::finishFan(ball);
    ball.closeFan(false);
    check(MultiScreenTestPeer::fanRunning(ball), "full dismissal retains animation");
    MotionPreferences::setPreview(QStringLiteral("reduced"));
    check(!fan->isVisible() && fan->overlayMode() == RadialFanOverlay::HiddenMode,
          "switching during dismissal still completes hide cleanup");
    MotionPreferences::setPreview(QStringLiteral("full"));
    check(!fan->isVisible(), "clearing reduced mode does not resurrect a dismissed fan");

    QRect target = ball.geometry().translated(-24, 18);
    MultiScreenTestPeer::place(ball, target);
    check(MultiScreenTestPeer::geometryRunning(ball), "full mode retains geometry animation");
    MultiScreenTestPeer::fade(ball, 0.63);
    MultiScreenTestPeer::pickup(ball);
    MotionPreferences::setPreview(QStringLiteral("reduced"));
    check(ball.geometry() == target && !MultiScreenTestPeer::geometryRunning(ball),
          "live reduced preview finishes movement at requested geometry");
    check(!MultiScreenTestPeer::opacityRunning(ball) && qAbs(MultiScreenTestPeer::opacity(ball) - 0.63) < 0.01,
          "live reduced preview finishes opacity at requested value");
    check(MultiScreenTestPeer::pickupStopped(ball), "live reduced preview stops pickup pulse");
    target.translate(12, -8);
    MultiScreenTestPeer::place(ball, target);
    check(ball.geometry() == target && !MultiScreenTestPeer::geometryRunning(ball),
          "new reduced geometry changes apply directly");
    ball.tuckToEdgeCapsule(true, true);
    check(ball.isEdgeTucked() && ball.isManualTucked() && !MultiScreenTestPeer::geometryRunning(ball),
          "manual tuck reaches capsule immediately and retains its state");
    ball.expandFromEdge();
    check(!ball.isEdgeTucked(), "capsule can still expand in reduced mode");

    MultiScreenTestPeer::hold(ball);
    check(MultiScreenTestPeer::holdPending(ball), "reduced mode retains 380ms hold threshold");
    MotionPreferences::setPreview(QStringLiteral("full"));
    check(MultiScreenTestPeer::holdPending(ball), "preview does not cancel pending hold");
    MultiScreenTestPeer::cancel(ball);
    MultiScreenTestPeer::aim(ball);
    MultiScreenTestPeer::advanceDwell(ball, 160);
    MotionPreferences::setPreview(QStringLiteral("reduced"));
    check(MultiScreenTestPeer::dwellPending(ball) && ball.gestureMode() == FloatingBall::GestureCrosshairAim,
          "reduced preview preserves dwell progress and original deadline");
    MultiScreenTestPeer::advanceDwell(ball, 320);
    check(ball.gestureMode() == FloatingBall::GestureCrosshairRect
              && fan->overlayMode() == RadialFanOverlay::CrosshairRectMode,
          "dwell completion still arms rectangle without executing capture");
    MultiScreenTestPeer::cancel(ball);
    check(fan->overlayMode() == RadialFanOverlay::HiddenMode, "crosshair cancel still hides overlay");
}
} // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    if (argc != 2 || !QDir::isAbsolutePath(QString::fromLocal8Bit(argv[1]))) return 2;
    const QString root = QString::fromLocal8Bit(argv[1]);
    if (!QDir().mkpath(root)) return 2;
    QTemporaryDir temporary(root + QStringLiteral("/motion-XXXXXX"));
    if (!temporary.isValid()) return 2;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temporary.path());
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       QStringLiteral("FloatingBall"), QStringLiteral("FloatingBall"));
    settings.setValue(QStringLiteral("accessibility/motion"), QStringLiteral("full"));
    settings.setValue(QStringLiteral("dock/initialized"), true);
    settings.setValue(QStringLiteral("ball/ringLayoutVersion"), 4);
    settings.setValue(QStringLiteral("ball/autoHideV4Migrated"), true);
    settings.setValue(QStringLiteral("ball/multiScreenEnabled"), false);
    settings.sync();
    auto *style = new MotionStyle;
    QApplication::setStyle(style);
    preferenceChecks(settings, *style);
    surfaceChecks();
    MotionPreferences::clearPreview();
    return failures ? 1 : 0;
}
