#include "relative_slider_horizontal.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QStyle>
#include <QStyleOptionSlider>

RelativeHorizontalSlider::RelativeHorizontalSlider(QWidget *parent)
    : QSlider(Qt::Horizontal, parent)
{
}

RelativeSliderLogic::Mapping RelativeHorizontalSlider::mapping() const
{
    QStyleOptionSlider option;
    initStyleOption(&option);
    const QRect groove = style()->subControlRect(QStyle::CC_Slider, &option,
                                                QStyle::SC_SliderGroove, this);
    const QRect handle = style()->subControlRect(QStyle::CC_Slider, &option,
                                                QStyle::SC_SliderHandle, this);
    return {minimum(), maximum(), double(groove.left() + handle.width() / 2),
            double(qMax(0, groove.width() - handle.width())), option.upsideDown};
}

bool RelativeHorizontalSlider::event(QEvent *event)
{
    if (event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide ||
        (event->type() == QEvent::EnabledChange && !isEnabled())) {
        m_gesture.cancel();
        QPointer<RelativeHorizontalSlider> guard(this);
        setSliderDown(false);
        if (!guard) return true;
    }
    return QSlider::event(event);
}

void RelativeHorizontalSlider::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::RightButton) {
        event->accept(); // A style may otherwise map right-click to an absolute jump.
        return;
    }
    if (event->button() != Qt::LeftButton) {
        QSlider::mousePressEvent(event);
        return;
    }
    event->accept();
    if (!isEnabled() || event->buttons() != Qt::LeftButton) return;
    if (focusPolicy() & Qt::ClickFocus) setFocus(Qt::MouseFocusReason);
    m_gesture.press(event->position().x(), sliderPosition());
    setSliderDown(true); // Never call the native left press (which jumps/pages).
}

void RelativeHorizontalSlider::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_gesture.pressed()) {
        QSlider::mouseMoveEvent(event);
        return;
    }
    event->accept();
    if (!isEnabled() || !(event->buttons() & Qt::LeftButton)) return;
    const auto result = m_gesture.move(event->position().x(), mapping());
    if (result.hasValue) setSliderPosition(result.value);
}

void RelativeHorizontalSlider::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::RightButton) {
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton || !m_gesture.pressed()) {
        QSlider::mouseReleaseEvent(event);
        return;
    }
    event->accept();
    const auto result = m_gesture.release(event->position().x(), mapping());
    QPointer<RelativeHorizontalSlider> guard(this);
    if (isEnabled() && result.hasValue) setSliderPosition(result.value);
    if (guard) setSliderDown(false);
}
