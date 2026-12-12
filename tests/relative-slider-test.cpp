// Standalone runner, no QtTest dependency. Hardware integration belongs to the
// separately injected action tests. All callbacks below are local counters.
#include "relative_slider_logic.h"
#include "relative_slider_horizontal.h"
#include "systempopover_widgets.h"
#include "quickdeck.h"
#include "uilanguage.h"

#include <QAccessible>
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QProxyStyle>
#include <QPointer>
#include <QSignalBlocker>
#include <QStyleOptionSlider>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
void check(bool ok, const char *label)
{
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
    std::printf("PASS: %s\n", label);
}

void mouse(QWidget &widget, QEvent::Type type, QPointF point,
           Qt::MouseButton button, Qt::MouseButtons buttons)
{
    QMouseEvent event(type, point, widget.mapToGlobal(point), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(&widget, &event);
}
void press(QWidget &widget, QPointF point)
{ mouse(widget, QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton); }
void move(QWidget &widget, QPointF point)
{ mouse(widget, QEvent::MouseMove, point, Qt::NoButton, Qt::LeftButton); }
void release(QWidget &widget, QPointF point)
{ mouse(widget, QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton); }
void key(QWidget &widget, int code, bool autoRepeat = false)
{
    QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier, QString(), autoRepeat);
    QApplication::sendEvent(&widget, &event);
}
void wheel(QWidget &widget, QPoint angle)
{
    QWheelEvent event(QPointF(20, 20), widget.mapToGlobal(QPointF(20, 20)),
                      QPoint(), angle, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&widget, &event);
}

void pureLogic()
{
    using Logic = RelativeSliderLogic;
    Logic logic;
    const Logic::Mapping up{0, 100, 10, 200, true};
    check(!logic.move(30, up).hasValue && !logic.release(30, up).tapped,
          "idle movement/release cannot edit");
    logic.press(30, 50); // Finger at 90%, value at 50%.
    check(logic.pressed() && !logic.dragging(), "press does not enter drag");
    check(!logic.move(25.001, up).hasValue && !logic.dragging(), "4.999px is below threshold");
    check(!logic.move(25, up).hasValue && logic.dragging(), "exact 5px crossing has zero jump");
    check(logic.move(5, up).value == 60, "up 10 percent from crossing anchor");
    check(logic.move(-15, up).value == 70, "up 20 percent is anchored, not accumulated");
    check(logic.move(45, up).value == 40, "down 10 percent from same anchor");
    check(logic.move(65, up).value == 30, "down 20 percent from same anchor");
    check(logic.move(1000, up).value == 0 && logic.move(-1000, up).value == 100,
          "relative values clamp at both bounds");
    const auto tail = logic.release(45, up);
    check(!tail.hasValue && !tail.tapped && !logic.pressed(),
          "displaced release closes drag without a new value");

    for (double delta : {-60.0, -5.0, 5.0, 60.0}) {
        logic.press(30, 50);
        const auto result = logic.release(30 + delta, up);
        check(!result.hasValue && !result.tapped, "release-only crossing cannot become abrupt tap");
    }
    logic.press(50, 50);
    const auto tap = logic.release(50, up);
    check(tap.tapped && tap.hasValue && tap.value == 80, "absolute 80 percent tap on release");
    logic.press(50, 50);
    const auto jitterTap = logic.release(54.999, up);
    check(jitterTap.tapped && jitterTap.value == 78, "subthreshold release uses release coordinate");

    int currentValue = 30;
    logic.press(30, currentValue);
    currentValue = 80; // External UI update between press and threshold crossing.
    const auto crossing = logic.move(25, up);
    if (crossing.hasValue) currentValue = crossing.value;
    check(currentValue == 80 && logic.dragging(), "crossing anchors position only after external update");
    const auto drag = logic.move(5, up);
    if (drag.hasValue) currentValue = drag.value;
    check(drag.hasValue && currentValue == 40, "drag uses captured press value 30 despite UI value 80");
    const auto farRelease = logic.release(-1000, up);
    if (farRelease.hasValue) currentValue = farRelease.value;
    check(!farRelease.hasValue && !farRelease.tapped && currentValue == 40,
          "far release preserves last drag-moved value 40");
    logic.press(100, 40);
    check(!logic.move(60, up).hasValue, "overshooting crossing anchors position without changing value");
    check(logic.move(40, up).value == 50, "overshooting crossing still uses press start value");
    logic.cancel();
    check(!logic.release(50, up).hasValue, "cancel suppresses later release");

    const Logic::Mapping right{-50, 50, 17, 200, false};
    logic.press(100, 0);
    logic.move(105, right);
    check(logic.move(105.98, right).value == 0, "relative delta rounds below half");
    check(logic.move(106, right).value == 1, "positive half rounds up");
    check(logic.move(104, right).value == -1, "negative half rounds down");
    check(logic.move(65, right).value == -20, "right/down axis supports negative values");
    check(!logic.release(1000, right).hasValue, "right/down drag ignores displaced release");

    const Logic::Mapping full{std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), 0, 200, false};
    logic.press(0, 0);
    logic.move(5, full);
    check(logic.move(1000, full).value == full.maximum &&
          logic.move(-1000, full).value == full.minimum, "full integer range has no subtraction overflow");
    logic.cancel();
    logic.press(10, 50);
    check(!logic.release(10, {0, 100, 0, 0, false}).hasValue, "collapsed track cannot edit");
    logic.press(10, 50);
    logic.move(15, {0, 100, 0, 200, false});
    const auto back = logic.release(10, {0, 100, 0, 200, false});
    check(!back.tapped && !back.hasValue, "returning to press on release keeps threshold-only drag unchanged");
}

void capsule(Qt::LayoutDirection direction, bool volume)
{
    CapsuleSlider slider(volume ? FloatingIcons::Volume : FloatingIcons::Sun, Qt::blue, Qt::white);
    slider.setAccessibleName(volume ? UiLanguage::text("音量") : UiLanguage::text("亮度"));
    slider.setLayoutDirection(direction);
    slider.setRange(volume ? 0 : 1, 100);
    slider.resize(80, 220); // 200px active axis, independent of layout direction.
    int edits = 0, icons = 0;
    slider.onValueChanged = [&](int) { ++edits; };
    if (volume) slider.onIconTapped = [&] { ++icons; };
    auto reset = [&](int value = 50) { slider.setValue(value); edits = icons = 0; };
    auto point = [](double y) { return QPointF(40, y); };
    reset();
    press(slider, point(30));
    check(slider.value() == 50 && edits == 0, "capsule 90 percent press produces zero callbacks");
    move(slider, QPointF(70, 25.001));
    check(edits == 0 && slider.value() == 50, "capsule threshold ignores horizontal movement");
    move(slider, point(25));
    check(edits == 0 && slider.value() == 50, "capsule exact crossover has zero jump");
    move(slider, point(5));
    check(slider.value() == 60 && edits == 1, "capsule relative plus 10 percent");
    move(slider, point(-15));
    check(slider.value() == 70 && edits == 2, "capsule relative plus 20 percent");
    move(slider, point(45));
    check(slider.value() == 40 && edits == 3, "capsule relative minus 10 percent");
    move(slider, point(65));
    check(slider.value() == 30 && edits == 4, "capsule relative minus 20 percent");
    move(slider, point(1000));
    check(slider.value() == slider.minimum() && edits == 5, "capsule minimum clamp");
    move(slider, point(1001));
    check(edits == 5, "capsule unchanged clamped value is silent");
    move(slider, point(-1000));
    check(slider.value() == 100 && edits == 6, "capsule maximum clamp");
    release(slider, point(-1000));
    check(edits == 6 && icons == 0, "capsule unchanged release is silent");

    for (double y : {25.0, 35.0, 90.0}) {
        reset(); press(slider, point(30)); release(slider, point(y));
        check(slider.value() == 50 && edits == 0 && icons == 0, "capsule release-only crossover stays unchanged");
    }
    reset(); press(slider, point(50));
    check(edits == 0, "capsule absolute tap waits for release");
    release(slider, point(50));
    check(slider.value() == 80 && edits == 1, "capsule absolute tap sets 80 percent");
    press(slider, point(50)); release(slider, point(50));
    check(edits == 1, "capsule repeated tap does not publish duplicate value");
    reset(); press(slider, point(50)); move(slider, QPointF(75, 50)); release(slider, QPointF(75, 50));
    check(slider.value() == 80 && edits == 1, "capsule perpendicular-only movement remains a tap");
    reset(); press(slider, point(30)); move(slider, point(25)); release(slider, point(5));
    check(slider.value() == 50 && edits == 0, "capsule threshold-only drag ignores release displacement");
    reset(30); press(slider, point(30)); slider.setValue(80);
    move(slider, point(25));
    check(slider.value() == 80 && edits == 0, "capsule external update survives silent crossing");
    move(slider, point(5));
    check(slider.value() == 40 && edits == 1, "capsule drag uses press start value after external update");
    release(slider, point(1000));
    check(slider.value() == 40 && edits == 1 && icons == 0, "capsule displaced release preserves last moved value");

    reset(); press(slider, point(200)); release(slider, point(200));
    check(volume ? (icons == 1 && edits == 0 && slider.value() == 50)
                 : (icons == 0 && edits == 1 && slider.value() == 6),
          "capsule volume icon toggles; brightness icon region is ordinary tap");
    reset(); press(slider, point(200)); release(slider, point(195));
    check(icons == 0 && edits == 0, "icon release-only crossing neither toggles nor jumps");
    reset(); press(slider, point(200)); move(slider, point(195));
    check(icons == 0 && edits == 0, "icon drag crossing is silent");
    move(slider, point(175)); release(slider, point(175));
    check(icons == 0 && edits == 1 && slider.value() == 60, "drag from either icon adjusts relative value");
    reset(); press(slider, point(200)); move(slider, point(196)); release(slider, point(196));
    check(volume ? (icons == 1 && edits == 0) : (icons == 0 && edits == 1),
          "subthreshold icon movement preserves icon semantics");

    reset();
    mouse(slider, QEvent::MouseButtonPress, point(100), Qt::RightButton, Qt::RightButton);
    mouse(slider, QEvent::MouseButtonRelease, point(100), Qt::RightButton, Qt::NoButton);
    check(icons == (volume ? 1 : 0) && edits == 0, "right-click mute remains volume-only");
    key(slider, Qt::Key_Space); key(slider, Qt::Key_Return); key(slider, Qt::Key_Enter);
    key(slider, Qt::Key_Space, true);
    check(icons == (volume ? 4 : 0) && edits == 0, "keyboard mute preserves nonrepeat activation");

    reset(); key(slider, Qt::Key_Up); key(slider, Qt::Key_Down);
    check(slider.value() == 50 && edits == 2, "capsule native axis keyboard increments retained");
    key(slider, Qt::Key_Right); key(slider, Qt::Key_Left);
    check(slider.value() == 50 && edits == 4, "capsule horizontal keyboard shortcuts retained in RTL too");
    key(slider, Qt::Key_End); key(slider, Qt::Key_PageDown);
    check(slider.value() == 90, "capsule End and PageDown retained");
    key(slider, Qt::Key_Home); key(slider, Qt::Key_PageUp);
    check(slider.value() == slider.minimum() + 10, "capsule Home and PageUp retained");
    reset(); wheel(slider, QPoint(120, 0));
    check(slider.value() == 50 && edits == 0, "capsule horizontal wheel remains ignored");
    wheel(slider, QPoint(0, 120)); wheel(slider, QPoint(0, -120));
    check(slider.value() == 50 && edits == 2, "capsule vertical wheel retains four-step edits");

    auto *iface = QAccessible::queryAccessibleInterface(&slider);
    check(iface && iface->role() == QAccessible::Slider && iface->valueInterface() && iface->actionInterface(),
          "capsule accessible slider interfaces retained");
    reset(); iface->valueInterface()->setCurrentValue(61);
    check(slider.value() == 61 && edits == 1, "capsule accessible value setter uses user callback");
    check(iface->actionInterface()->actionNames().contains(QAccessibleActionInterface::pressAction()) == volume,
          "only volume advertises accessible icon action");
    if (volume) iface->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    check(icons == (volume ? 1 : 0), "accessible icon invokes local action");
    reset(); press(slider, point(30)); slider.setEnabled(false); slider.setEnabled(true);
    release(slider, point(50));
    check(slider.value() == 50 && edits == 0 && icons == 0, "disable cancels capsule gesture");
    slider.setEnabled(false);
    iface->valueInterface()->setCurrentValue(20);
    key(slider, Qt::Key_Up); wheel(slider, QPoint(0, 120));
    press(slider, point(50)); release(slider, point(50));
    check(slider.value() == 50 && edits == 0 && icons == 0, "disabled capsule cannot invoke value or icon actions");
    check(slider.focusPolicy() == Qt::StrongFocus, "capsule keyboard focus policy preserved");
}

// Deliberately asymmetric style: a 240px groove at x=17 with a 40px handle
// leaves exactly 200px of travel. Widget width is unrelated to this travel.
class OffsetSliderStyle final : public QProxyStyle
{
public:
    int styleHint(StyleHint hint, const QStyleOption *option = nullptr,
                  const QWidget *widget = nullptr, QStyleHintReturn *returnData = nullptr) const override
    {
        if (hint == SH_Slider_AbsoluteSetButtons) return Qt::RightButton;
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }

    QRect subControlRect(ComplexControl control, const QStyleOptionComplex *option,
                         SubControl subControl, const QWidget *widget = nullptr) const override
    {
        if (control == CC_Slider) {
            if (subControl == SC_SliderGroove) return QRect(17, 15, 240, 6);
            if (subControl == SC_SliderHandle) {
                const auto *slider = qstyleoption_cast<const QStyleOptionSlider *>(option);
                if (slider) return QRect(17 + sliderPositionFromValue(slider->minimum, slider->maximum,
                    slider->sliderPosition, 200, slider->upsideDown), 3, 40, 30);
            }
        }
        return QProxyStyle::subControlRect(control, option, subControl, widget);
    }
};

struct Track {
    double start;
    double span;
    bool reversed;
    double at(double fraction) const { return start + span * (reversed ? 1.0 - fraction : fraction); }
};
Track track(QSlider &slider)
{
    QStyleOptionSlider option;
    option.initFrom(&slider);
    option.orientation = Qt::Horizontal;
    // Match QSlider::initStyleOption: :horizontal rules use the state flag,
    // and RTL is represented by upsideDown rather than the style direction.
    option.state |= QStyle::State_Horizontal;
    option.minimum = slider.minimum(); option.maximum = slider.maximum();
    option.sliderPosition = slider.sliderPosition(); option.sliderValue = slider.value();
    option.upsideDown = slider.invertedAppearance() != (slider.layoutDirection() == Qt::RightToLeft);
    option.direction = Qt::LeftToRight;
    const auto groove = slider.style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, &slider);
    const auto handle = slider.style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, &slider);
    return {double(groove.x() + handle.width() / 2), double(groove.width() - handle.width()), option.upsideDown};
}

void horizontal(QSlider &slider, Qt::LayoutDirection direction, bool inverted)
{
    check(dynamic_cast<RelativeHorizontalSlider *>(&slider), "actual widget uses RelativeHorizontalSlider");
    check(slider.orientation() == Qt::Horizontal, "relative slider constructor is horizontal");
    slider.setLayoutDirection(direction); slider.setInvertedAppearance(inverted);
    slider.setTracking(true); slider.setEnabled(true); slider.resize(340, 40); slider.ensurePolished();
    const Track geometry = track(slider);
    check(geometry.span > 40, "style provides usable handle travel");
    auto point = [](double x) { return QPointF(x, 20); };
    int edits = 0, pressed = 0, moved = 0, released = 0;
    const auto valueConnection = QObject::connect(&slider, &QSlider::valueChanged, &slider, [&](int) { ++edits; });
    const auto pressConnection = QObject::connect(&slider, &QSlider::sliderPressed, &slider, [&] { ++pressed; });
    const auto moveConnection = QObject::connect(&slider, &QSlider::sliderMoved, &slider, [&](int) { ++moved; });
    const auto releaseConnection = QObject::connect(&slider, &QSlider::sliderReleased, &slider, [&] { ++released; });
    auto reset = [&](int value = 50) {
        const QSignalBlocker blocker(&slider);
        slider.setValue(value); edits = pressed = moved = released = 0;
    };
    auto expected = [&](double fraction) {
        return std::clamp(int(std::round(50 + fraction * (double(slider.maximum()) - slider.minimum()))),
                          slider.minimum(), slider.maximum());
    };
    const double sign = geometry.reversed ? -1.0 : 1.0;
    const double origin = geometry.at(0.9), anchor = origin + sign * 5;
    reset(); press(slider, point(origin));
    check(slider.value() == 50 && edits == 0 && pressed == 1 && slider.isSliderDown(),
          "horizontal 90 percent press is silent and emits normal sliderPressed");
    move(slider, QPointF(origin + sign * 4.999, 300));
    check(slider.value() == 50 && edits == 0 && moved == 0, "horizontal threshold ignores perpendicular movement");
    move(slider, point(anchor));
    check(slider.value() == 50 && edits == 0 && moved == 0, "horizontal exact crossover has zero jump");
    for (double fraction : {0.1, 0.2, -0.1, -0.2}) {
        move(slider, point(anchor + sign * geometry.span * fraction));
        check(slider.value() == expected(fraction), "horizontal relative plus/minus 10/20 percent follows RTL/inversion");
    }
    check(edits == 4 && moved == 4, "horizontal publishes one valueChanged/sliderMoved per actual change");
    move(slider, point(anchor - sign * geometry.span * 2));
    check(slider.value() == slider.minimum() && edits == 5, "horizontal lower bound clamps");
    move(slider, point(anchor - sign * geometry.span * 3));
    check(edits == 5 && moved == 5, "horizontal repeated bound is silent");
    move(slider, point(anchor + sign * geometry.span * 2));
    release(slider, point(anchor + sign * geometry.span * 2));
    check(slider.value() == slider.maximum() && edits == 6 && moved == 6 && released == 1 && !slider.isSliderDown(),
          "horizontal upper bound and release preserve normal signals");

    for (double delta : {-50.0, -5.0, 5.0, 50.0}) {
        reset(); press(slider, point(origin)); release(slider, point(origin + delta));
        check(slider.value() == 50 && edits == 0 && moved == 0 && pressed == 1 && released == 1,
              "horizontal release-only crossing cannot tap or emit value change");
    }
    reset(); press(slider, point(geometry.at(0.8)));
    check(edits == 0 && slider.value() == 50, "horizontal absolute tap waits for release");
    release(slider, point(geometry.at(0.8)));
    const int tapValue = int(std::round(slider.minimum() + 0.8 * (double(slider.maximum()) - slider.minimum())));
    check(slider.value() == tapValue && edits == 1 && pressed == 1 && released == 1,
          "horizontal tap sets absolute 80 percent in RTL/inverted layouts");
    press(slider, point(geometry.at(0.8))); release(slider, point(geometry.at(0.8)));
    check(edits == 1, "horizontal repeated tap never synthesizes valueChanged");
    reset(); press(slider, point(geometry.at(.8)));
    const double tapReleaseAxis = geometry.at(.8) + sign * 4;
    release(slider, point(tapReleaseAxis));
    const double tapReleaseFraction = .8 + 4 / geometry.span;
    check(slider.value() == int(std::round(slider.minimum()
              + tapReleaseFraction * (double(slider.maximum()) - slider.minimum()))) && edits == 1,
          "horizontal subthreshold click uses absolute release coordinate");
    reset(); press(slider, point(origin)); move(slider, QPointF(origin, 300)); release(slider, QPointF(origin, 300));
    check(edits == 1 && slider.value() == int(std::round(slider.minimum() + .9 * (double(slider.maximum()) - slider.minimum()))),
          "horizontal perpendicular-only movement remains absolute tap");
    reset(); press(slider, point(origin)); move(slider, point(anchor));
    release(slider, point(anchor + sign * geometry.span * .1));
    check(slider.value() == 50 && edits == 0, "horizontal threshold-only drag ignores release displacement");

    reset(30); press(slider, point(origin)); slider.setValue(80); edits = 0;
    move(slider, point(anchor));
    check(slider.value() == 80 && edits == 0, "horizontal external update survives silent crossing");
    move(slider, point(anchor + sign * geometry.span * .1));
    check(slider.value() == int(std::round(30 + .1 * (double(slider.maximum()) - slider.minimum()))) && edits == 1,
          "horizontal drag uses captured press start value after external update");
    const int lastMovedValue = slider.value();
    release(slider, point(anchor - sign * geometry.span * 2));
    check(slider.value() == lastMovedValue && edits == 1 && released == 1,
          "horizontal displaced release preserves last drag-moved value");

    reset();
    mouse(slider, QEvent::MouseButtonPress, point(geometry.at(.8)), Qt::RightButton, Qt::RightButton);
    mouse(slider, QEvent::MouseButtonRelease, point(geometry.at(.8)), Qt::RightButton, Qt::NoButton);
    check(slider.value() == 50 && edits == 0 && pressed == 0 && moved == 0 && released == 0
              && !slider.isSliderDown(),
          "horizontal right-click never reaches style default absolute setting");

    QSlider native(Qt::Horizontal);
    native.setRange(slider.minimum(), slider.maximum()); native.setLayoutDirection(direction);
    native.setInvertedAppearance(inverted);
    check(slider.focusPolicy() == native.focusPolicy(), "horizontal inherits native focus policy");
    for (bool invertedControls : {false, true}) {
        slider.setInvertedControls(invertedControls); native.setInvertedControls(invertedControls);
        reset(); native.setValue(50);
        for (int code : {Qt::Key_Right, Qt::Key_Left, Qt::Key_Up, Qt::Key_Down,
                         Qt::Key_PageUp, Qt::Key_PageDown, Qt::Key_Home, Qt::Key_End}) {
            key(slider, code); key(native, code);
            check(slider.value() == native.value(), "horizontal native keyboard behavior retained");
        }
        reset(); native.setValue(50);
        for (QPoint angle : {QPoint(0, 120), QPoint(0, -120), QPoint(120, 0)}) {
            wheel(slider, angle); wheel(native, angle);
            check(slider.value() == native.value(), "horizontal native wheel behavior retained");
        }
    }
    auto *iface = QAccessible::queryAccessibleInterface(&slider);
    check(iface && iface->role() == QAccessible::Slider && iface->valueInterface(), "horizontal native accessibility retained");
    reset(); iface->valueInterface()->setCurrentValue(61);
    check(slider.value() == 61 && edits == 1, "horizontal accessible edits emit actual value change");
    iface->valueInterface()->setCurrentValue(61);
    check(edits == 1, "horizontal accessible repeated value stays silent");
    reset(); press(slider, point(origin)); slider.setEnabled(false); slider.setEnabled(true);
    release(slider, point(geometry.at(.8)));
    check(slider.value() == 50 && edits == 0 && !slider.isSliderDown(), "disable cancels horizontal gesture");
    QObject::disconnect(valueConnection); QObject::disconnect(pressConnection);
    QObject::disconnect(moveConnection); QObject::disconnect(releaseConnection);
}

void nonTracking()
{
    RelativeHorizontalSlider slider(nullptr);
    auto *style = new OffsetSliderStyle;
    style->setParent(&slider); slider.setStyle(style);
    slider.resize(340, 40); slider.setRange(0, 100); slider.setValue(50); slider.setTracking(false);
    int edits = 0, moves = 0, releases = 0;
    QObject::connect(&slider, &QSlider::valueChanged, &slider, [&](int) { ++edits; });
    QObject::connect(&slider, &QSlider::sliderMoved, &slider, [&](int) { ++moves; });
    QObject::connect(&slider, &QSlider::sliderReleased, &slider, [&] { ++releases; });
    press(slider, QPointF(100, 20)); move(slider, QPointF(105, 20)); move(slider, QPointF(125, 20));
    check(slider.value() == 50 && slider.sliderPosition() == 60 && edits == 0 && moves == 1,
          "tracking=false moves handle without valueChanged before release");
    release(slider, QPointF(1000, 20));
    check(slider.value() == 60 && slider.sliderPosition() == 60 && edits == 1 && moves == 1 && releases == 1,
          "tracking=false commits last moved position once despite displaced release");
}

void synchronousDeletion()
{
    for (auto type : {QEvent::UngrabMouse, QEvent::Hide}) {
        QPointer<RelativeHorizontalSlider> slider = new RelativeHorizontalSlider(nullptr);
        press(*slider, QPointF(30, 20));
        QObject::connect(slider.data(), &QSlider::sliderReleased, slider.data(),
                         [widget = slider.data()] { delete widget; });
        QEvent event(type);
        QApplication::sendEvent(slider.data(), &event);
        check(slider.isNull(), "gesture cancellation tolerates synchronous deletion from sliderReleased");
    }
    QPointer<RelativeHorizontalSlider> slider = new RelativeHorizontalSlider(nullptr);
    press(*slider, QPointF(30, 20));
    QObject::connect(slider.data(), &QSlider::sliderReleased, slider.data(),
                     [widget = slider.data()] { delete widget; });
    release(*slider, QPointF(1000, 20));
    check(slider.isNull(), "pointer release tolerates synchronous deletion from sliderReleased");
}

void focus()
{
    QWidget panel;
    RelativeHorizontalSlider horizontal(&panel);
    CapsuleSlider vertical(FloatingIcons::Volume, Qt::blue, Qt::white, &panel);
    horizontal.setGeometry(0, 0, 340, 40); vertical.setGeometry(0, 50, 80, 220);
    panel.resize(400, 300); panel.show(); panel.activateWindow();
    QApplication::processEvents(); // Only inert local widgets exist at this point.
    horizontal.setFocus();
    check(horizontal.hasFocus(), "horizontal remains reachable by keyboard focus");
    press(vertical, QPointF(40, 30)); release(vertical, QPointF(40, 30));
    check(vertical.hasFocus(), "capsule pointer press preserves keyboard focus");
    press(horizontal, QPointF(100, 20)); release(horizontal, QPointF(100, 20));
    check(horizontal.hasFocus(), "horizontal pointer press preserves native click focus");
}

void actualDeck()
{
    check(QGuiApplication::platformName() == QStringLiteral("offscreen"), "deck fixture requires offscreen QPA");
    QuickDeck deck; // Do not reveal: no sync/query path, no native window.
    auto *brightness = deck.findChild<QSlider *>(QStringLiteral("deckBrightnessSlider"));
    auto *volume = deck.findChild<QSlider *>(QStringLiteral("deckVolumeSlider"));
    check(brightness && volume, "actual QuickDeck exposes both named sliders");
    // Disconnect all production slider callbacks BEFORE even programmatic
    // changes. Stop and disconnect every timer BEFORE any event processing.
    // These tests intentionally exercise widget gestures, not action wiring.
    for (auto *slider : {brightness, volume}) QObject::disconnect(slider, nullptr, nullptr, nullptr);
    for (auto *timer : deck.findChildren<QTimer *>()) {
        timer->stop(); QObject::disconnect(timer, nullptr, nullptr, nullptr);
    }
    for (auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        for (bool inverted : {false, true}) {
            horizontal(*brightness, direction, inverted);
            horizontal(*volume, direction, inverted);
        }
    }
    for (auto *timer : deck.findChildren<QTimer *>()) check(!timer->isActive(), "deck timers remain inert");
    // Synchronous destruction; never drain events or trigger production setters.
}
} // namespace

int main(int argc, char **argv)
{
    pureLogic();
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    focus();
    for (auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        capsule(direction, true); capsule(direction, false);
        RelativeHorizontalSlider slider(nullptr);
        auto *style = new OffsetSliderStyle;
        style->setParent(&slider); slider.setStyle(style); slider.setRange(0, 100);
        check(track(slider).start == 37 && track(slider).span == 200,
              "style geometry uses handle center and travel, not widget width");
        horizontal(slider, direction, false); horizontal(slider, direction, true);
    }
    nonTracking();
    synchronousDeletion();
    actualDeck();
    return 0;
}
