#include "systempopover_widgets.h"
#include "adaptive_ui.h"
#include <QEvent>
#include <QAccessible>
#include <QKeyEvent>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

CapsuleSlider::CapsuleSlider(FloatingIcons::Icon icon, const QColor &fillColor,
              const QColor &emptyIconColor, QWidget *parent)
    : QWidget(parent)
    , m_icon(icon)
    , m_fillColor(fillColor)
    , m_emptyIconColor(emptyIconColor)
{
    installSystemPopoverAccessibility();
    setFocusPolicy(Qt::StrongFocus);
    setProperty("panelKeyboardControl", true);
    setProperty("panelKeyboardRole", "slider");
    updateBadgeMinimum();
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover);
}

void CapsuleSlider::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::ApplicationFontChange) {
        updateBadgeMinimum();
        updateGeometry();
        update();
    }
}

void CapsuleSlider::setRange(int minVal, int maxVal)
{
    m_min = minVal;
    m_max = qMax(minVal + 1, maxVal);
    setValue(m_value);
}

void CapsuleSlider::setValue(int val)
{
    const int clamped = qBound(m_min, val, m_max);
    if (clamped == m_value) return;
    m_value = clamped;
    QAccessibleValueChangeEvent changed(this, m_value);
    QAccessible::updateAccessibility(&changed);
    update();
}

int CapsuleSlider::value() const { return m_value; }

void CapsuleSlider::setIcon(FloatingIcons::Icon icon)
{
    if (m_icon == icon) return;
    m_icon = icon;
    update();
}

QFont CapsuleSlider::badgeFont() const
{
    QFont f = font();
    f.setWeight(m_dragging ? QFont::Bold : QFont::DemiBold);
    return f;
}

QRectF CapsuleSlider::badgeRect() const
{
    const QFontMetricsF metrics(badgeFont(), this);
    return QRectF(2.5, 8.5, width() - 5.0,
                  qCeil(metrics.boundingRect(QRectF(), Qt::TextSingleLine, m_badgeText).height()) + 4);
}

void CapsuleSlider::updateBadgeMinimum()
{
    QFont f = font();
    f.setWeight(QFont::Bold);
    const QFontMetricsF metrics(f, this);
    const auto readout = metrics.boundingRect(QRectF(), Qt::TextSingleLine, m_badgeText);
    setMinimumSize(qMax(52, qCeil(qMax(readout.width(), metrics.horizontalAdvance(QStringLiteral("100%")))) + 12),
                   qMax(118, qCeil(qMax(readout.height(), metrics.height()) * 6)));
}

void CapsuleSlider::setBadgeText(const QString &text)
{
    if (m_badgeText == text) return;
    m_badgeText = text;
    updateBadgeMinimum();
    update();
}

void CapsuleSlider::setMutedAppearance(bool muted)
{
    if (m_muted == muted) return;
    m_muted = muted;
    update();
}

void CapsuleSlider::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal radius = 16.0;

    QPainterPath track;
    track.addRoundedRect(r, radius, radius);
    p.fillPath(track, QColor(255, 255, 255, m_dragging ? 16 : 10));

    const qreal frac = isEnabled()
        ? qBound(0.0, qreal(m_value - m_min) / qreal(m_max - m_min), 1.0)
        : 0.0;
    const qreal fillH = r.height() * frac;
    const qreal fillTop = r.bottom() - fillH;

    if (fillH > 0.5) {
        p.save();
        p.setClipPath(track);
        QRectF fillRect(r.left(), fillTop, r.width(), fillH + 1.0);
        const QColor baseCol = m_muted ? QColor(148, 163, 184) : m_fillColor;
        QLinearGradient fillGrad(QPointF(r.left(), fillTop), QPointF(r.left(), r.bottom()));
        if (m_muted) {
            fillGrad.setColorAt(0.0, QColor(148, 163, 184, 72));
            fillGrad.setColorAt(1.0, QColor(100, 116, 139, 36));
        } else {
            const int topA = m_dragging ? 128 : 96;
            const int botA = m_dragging ? 72 : 48;
            fillGrad.setColorAt(0.0, QColor(baseCol.red(), baseCol.green(), baseCol.blue(), topA));
            fillGrad.setColorAt(1.0, QColor(baseCol.red(), baseCol.green(), baseCol.blue(), botA));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(fillGrad);
        p.drawRect(fillRect);

        // Luminous liquid-glass meniscus line right at the fluid level
        if (frac < 0.985) {
            const QColor meniscus = m_muted
                ? QColor(203, 213, 225, 120)
                : QColor(qMin(255, baseCol.red() + 42),
                         qMin(255, baseCol.green() + 42),
                         qMin(255, baseCol.blue() + 42),
                         m_dragging ? 240 : 195);
            p.setPen(QPen(meniscus, m_dragging ? 1.8 : 1.4));
            p.drawLine(QPointF(r.left() + 1.0, fillTop + 0.7),
                       QPointF(r.right() - 1.0, fillTop + 0.7));
        }
        p.restore();
    }

    // Crisp obsidian optical rim
    QLinearGradient rim(r.topLeft(), r.bottomRight());
    if (m_muted) {
        rim.setColorAt(0.0, QColor(251, 113, 133, 145));
        rim.setColorAt(1.0, QColor(251, 113, 133, 72));
    } else if (m_dragging) {
        rim.setColorAt(0.0, QColor(255, 255, 255, 135));
        rim.setColorAt(1.0, QColor(m_fillColor.red(), m_fillColor.green(), m_fillColor.blue(), 120));
    } else {
        rim.setColorAt(0.0, QColor(255, 255, 255, 36));
        rim.setColorAt(0.5, QColor(255, 255, 255, 16));
        rim.setColorAt(1.0, QColor(255, 255, 255, 24));
    }
    p.setPen(QPen(QBrush(rim), m_dragging ? 1.3 : 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawPath(track);

    // Top numeric readout (clean ice-white typography; never flips to harsh black)
    if (!m_badgeText.isEmpty()) {
        p.setFont(badgeFont());
        const QColor txtColor = m_muted
            ? QColor("#fda4af")
            : (m_dragging ? QColor("#ffffff")
                          : (frac <= 0.01 ? QColor(186, 196, 210, 170) : QColor(242, 246, 252, 225)));
        p.setPen(txtColor);
        p.drawText(badgeRect(), Qt::AlignCenter, m_badgeText);
    }

    // Bottom centered vector icon tinted smoothly to match liquid fill
    const qreal iconSize = 18.0;
    const QRectF iconRect(r.center().x() - iconSize * 0.5,
                          r.bottom() - iconSize - 12.0,
                          iconSize, iconSize);
    const QColor iconColor = m_muted
        ? QColor("#fb7185")
        : (frac > 0.02 ? m_emptyIconColor : QColor(168, 178, 194, 175));
    FloatingIcons::draw(p, m_icon, iconRect, iconColor);
    if (hasFocus()) {
        p.setPen(QPen(QColor("#7cc8ff"), 2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(rect().adjusted(2, 2, -3, -3), 14, 14);
    }
}

void CapsuleSlider::mousePressEvent(QMouseEvent *e)
{
    if (!isEnabled()) return;
    if (e->button() == Qt::RightButton && onIconTapped) {
        e->accept();
        activateIcon();
        return;
    }
    if (e->button() == Qt::LeftButton) {
        setFocus(Qt::MouseFocusReason);
        m_dragging = true; // Press highlight also covers the pre-threshold phase.
        m_gesture.press(e->position().y(), m_value);
        m_pressedIconZone = (onIconTapped && e->position().y() >= height() - 44.0);
        update();
        e->accept();
    }
}

void CapsuleSlider::mouseMoveEvent(QMouseEvent *e)
{
    if (!isEnabled()) return;
    if (m_gesture.pressed() && (e->buttons() & Qt::LeftButton)) {
        const auto result = m_gesture.move(e->position().y(), sliderMapping());
        e->accept();
        if (result.hasValue) setUserValue(result.value);
    }
}

void CapsuleSlider::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && m_gesture.pressed()) {
        const auto result = m_gesture.release(e->position().y(), sliderMapping());
        const bool shouldToggleIcon = result.tapped && m_pressedIconZone && onIconTapped;
        m_dragging = false;
        m_pressedIconZone = false;
        update();
        e->accept();
        if (shouldToggleIcon) {
            activateIcon();
        } else if (result.hasValue) {
            setUserValue(result.value);
        }
    }
}

void CapsuleSlider::wheelEvent(QWheelEvent *e)
{
    if (!isEnabled()) return;
    if (e->angleDelta().y() == 0) {
        e->ignore();
        return;
    }
    const int step = (e->angleDelta().y() > 0) ? 4 : -4;
    const int next = qBound(m_min, m_value + step, m_max);
    setUserValue(next);
    e->accept();
}

RelativeSliderLogic::Mapping CapsuleSlider::sliderMapping() const
{
    return {m_min, m_max, 10.0, double(qMax(0, height() - 20)), true};
}

bool CapsuleSlider::event(QEvent *event)
{
    if (event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide ||
        (event->type() == QEvent::EnabledChange && !isEnabled())) {
        m_gesture.cancel();
        m_dragging = false;
        m_pressedIconZone = false;
        update();
    }
    return QWidget::event(event);
}

IosToggleSwitch::IosToggleSwitch(QWidget *parent)
    : QWidget(parent)
{
    installSystemPopoverAccessibility();
    setFocusPolicy(Qt::StrongFocus);
    setProperty("panelKeyboardControl", true);
    setProperty("panelKeyboardRole", "toggle");
    const int h = qMax(26, AdaptiveUi::minControlHeight(font()));
    setFixedSize(qRound(h * 44.0 / 26.0), h);
    setCursor(Qt::PointingHandCursor);
}

void IosToggleSwitch::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::ApplicationFontChange) {
        const int h = qMax(26, AdaptiveUi::minControlHeight(font()));
        setFixedSize(qRound(h * 44.0 / 26.0), h);
    }
}

void IosToggleSwitch::setChecked(bool checked)
{
    if (m_checked == checked) return;
    m_checked = checked;
    QAccessible::State state;
    state.checked = true;
    QAccessibleStateChangeEvent changed(this, state);
    QAccessible::updateAccessibility(&changed);
    update();
}

bool IosToggleSwitch::isChecked() const { return m_checked; }

void IosToggleSwitch::setOnColor(const QColor &color)
{
    m_onColor = color;
    update();
}

void IosToggleSwitch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal rad = r.height() * 0.5;
    QColor track = m_checked ? m_onColor : QColor(255, 255, 255, 34);
    if (!isEnabled()) track.setAlpha(track.alpha() / 2);

    p.setPen(QPen(m_checked ? QColor(255, 255, 255, 36) : QColor(255, 255, 255, 30), 1.0));
    p.setBrush(track);
    p.drawRoundedRect(r, rad, rad);

    const qreal knobD = r.height() - 4.0;
    const qreal knobX = m_checked ? (r.right() - knobD - 2.0) : (r.left() + 2.0);
    const QRectF knob(knobX, r.top() + 2.0, knobD, knobD);

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 42));
    p.drawEllipse(knob.translated(0.0, 1.0));
    p.setBrush(isEnabled() ? QColor("#ffffff") : QColor(226, 232, 240, 180));
    p.drawEllipse(knob);
    if (hasFocus()) {
        p.setPen(QPen(QColor("#7cc8ff"), 2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(rect().adjusted(2, 2, -3, -3), rad, rad);
    }
}

void IosToggleSwitch::mouseReleaseEvent(QMouseEvent *e)
{
    if (isEnabled() && e->button() == Qt::LeftButton && rect().contains(e->position().toPoint())) {
        if (onToggled) onToggled();
        e->accept();
        return;
    }
    QWidget::mouseReleaseEvent(e);
}

void CapsuleSlider::setUserValue(int value)
{
    if (!isEnabled()) return;
    const int before = m_value;
    setValue(value);
    if (before != m_value && onValueChanged) onValueChanged(m_value);
}

void CapsuleSlider::activateIcon()
{
    if (isEnabled() && onIconTapped) onIconTapped();
}

void CapsuleSlider::keyPressEvent(QKeyEvent *e)
{
    if (!isEnabled() || (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        QWidget::keyPressEvent(e);
        return;
    }
    switch (e->key()) {
    case Qt::Key_Up: case Qt::Key_Right: setUserValue(m_value + 1); break;
    case Qt::Key_Down: case Qt::Key_Left: setUserValue(m_value - 1); break;
    case Qt::Key_PageUp: setUserValue(m_value + 10); break;
    case Qt::Key_PageDown: setUserValue(m_value - 10); break;
    case Qt::Key_Home: setUserValue(m_min); break;
    case Qt::Key_End: setUserValue(m_max); break;
    case Qt::Key_Space: case Qt::Key_Return: case Qt::Key_Enter:
        if (!onIconTapped) { e->ignore(); return; }
        if (!e->isAutoRepeat()) activateIcon();
        break;
    default: QWidget::keyPressEvent(e); return;
    }
    e->accept();
}

void IosToggleSwitch::toggle()
{
    if (isEnabled() && onToggled) onToggled();
}

void IosToggleSwitch::keyPressEvent(QKeyEvent *e)
{
    if (isEnabled() && !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) &&
        (e->key() == Qt::Key_Space || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) {
        if (!e->isAutoRepeat()) toggle();
        e->accept();
        return;
    }
    QWidget::keyPressEvent(e);
}
