#include "uikit_widgets.h"
#include <QEvent>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QLayout>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QStyle>
#include <QStyleOptionButton>

namespace UiKit {

namespace DesignTokens {
QFont monospaceFont(QFont::Weight weight, int pixelSize)
{
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setWeight(weight);
    if (pixelSize > 0) f.setPixelSize(pixelSize);
    return f;
}
} // namespace DesignTokens

LayoutButton::LayoutButton(QWidget *parent) : QPushButton(parent)
{
    QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
}

QSize LayoutButton::sizeHint() const
{
    return layout() ? layout()->totalSizeHint() : QPushButton::sizeHint();
}

QSize LayoutButton::minimumSizeHint() const
{
    return layout() ? layout()->totalMinimumSize() : QPushButton::minimumSizeHint();
}

bool LayoutButton::hasHeightForWidth() const
{
    return layout() ? layout()->hasHeightForWidth() : QPushButton::hasHeightForWidth();
}

int LayoutButton::heightForWidth(int width) const
{
    if (!layout()) return QPushButton::heightForWidth(width);
    const int height = layout()->hasHeightForWidth()
        ? layout()->totalHeightForWidth(width) : layout()->totalSizeHint().height();
    return qMax(layout()->totalMinimumSize().height(), height);
}

SmoothCircleButton::SmoothCircleButton(QWidget *parent) : QToolButton(parent)
{
    setAttribute(Qt::WA_Hover, true);
    setAttribute(Qt::WA_MacShowFocusRect, false);
    setAutoFillBackground(false);
    setProperty("panelKeyboardFocusStyle", true);
    setStyleSheet(QStringLiteral("QToolButton { background:transparent; border:none; outline:none; }"));
}

void SmoothCircleButton::setCircleColors(const QColor &bg, const QColor &border,
                                         const QColor &hoverBg, const QColor &hoverBorder)
{
    m_bg = bg;
    m_border = border;
    m_hoverBg = hoverBg;
    m_hoverBorder = hoverBorder;
    update();
}

void SmoothCircleButton::setVectorIcon(FloatingIcons::Icon icon, const QColor &ink, int px)
{
    m_hasVectorIcon = true;
    m_icon = icon;
    m_iconInk = ink;
    m_iconPx = px;
    setIcon(FloatingIcons::make(icon, ink, px));
    setIconSize(QSize(px, px));
    update();
}

void SmoothCircleButton::setSupportsUnread(bool enabled)
{
    m_supportsUnread = enabled;
    update();
}

bool SmoothCircleButton::event(QEvent *e)
{
    if (e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverLeave
        || e->type() == QEvent::DynamicPropertyChange) {
        update();
    }
    return QToolButton::event(e);
}

void SmoothCircleButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform, true);

    const bool hovered = isEnabled() && (underMouse() || isDown());
    const bool unread = m_supportsUnread && property("unread").toBool();
    QColor bg = unread ? (hovered ? QColor(255, 77, 109, 74) : QColor(255, 77, 109, 46))
                       : (hovered ? m_hoverBg : m_bg);
    QColor border = unread ? QColor(255, 107, 138, 150)
                           : (hovered ? m_hoverBorder : m_border);
    if (isDown() && isEnabled()) bg = bg.lighter(115);
    if (!isEnabled()) {
        bg.setAlpha(qRound(bg.alpha() * 0.55));
        border.setAlpha(qRound(border.alpha() * 0.55));
    }

    const qreal side = qMin(width(), height());
    const QRectF circle((width() - side) * 0.5 + 0.75,
                        (height() - side) * 0.5 + 0.75,
                        qMax(1.0, side - 1.5),
                        qMax(1.0, side - 1.5));
    p.setPen(QPen(border, 1.0));
    p.setBrush(bg);
    p.drawEllipse(circle);

    if (hasFocus() && isEnabled()) {
        p.setPen(QPen(DesignTokens::focusRing(), 1.35));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(circle);
    }

    if (m_hasVectorIcon) {
        QColor ink = unread ? QColor(QStringLiteral("#ffe4e6")) : m_iconInk;
        if (!isEnabled()) ink.setAlpha(qRound(ink.alpha() * 0.5));
        const qreal iconSide = qMax(8.0, qMin(qreal(m_iconPx), side - 10.0));
        const QRectF iconRect(circle.center().x() - iconSide * 0.5,
                              circle.center().y() - iconSide * 0.5,
                              iconSide, iconSide);
        FloatingIcons::draw(p, m_icon, iconRect, ink);
    } else if (!icon().isNull()) {
        const QSize sz = iconSize().isValid() ? iconSize() : QSize(16, 16);
        const QRect iconRect(qRound(circle.center().x() - sz.width() * 0.5),
                             qRound(circle.center().y() - sz.height() * 0.5),
                             sz.width(), sz.height());
        icon().paint(&p, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
    }
}

SmoothPillButton::SmoothPillButton(QWidget *parent) : QToolButton(parent)
{
    setAttribute(Qt::WA_Hover, true);
    setAttribute(Qt::WA_MacShowFocusRect, false);
    setAutoFillBackground(false);
    setProperty("panelKeyboardFocusStyle", true);
}

void SmoothPillButton::setVectorIcon(FloatingIcons::Icon icon, const QColor &ink, int px)
{
    m_hasVectorIcon = true;
    m_icon = icon;
    m_iconInk = ink;
    m_iconPx = px;
    setIcon(FloatingIcons::make(icon, ink, px));
    setIconSize(QSize(px, px));
    update();
}

void SmoothPillButton::setAccentAware(bool enabled)
{
    m_accentAware = enabled;
    update();
}

bool SmoothPillButton::event(QEvent *e)
{
    if (e->type() == QEvent::HoverEnter || e->type() == QEvent::HoverLeave
        || e->type() == QEvent::DynamicPropertyChange) {
        update();
    }
    return QToolButton::event(e);
}

void SmoothPillButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform, true);

    const bool hovered = isEnabled() && (underMouse() || isDown());
    QColor bg(255, 255, 255, hovered ? 24 : 12);
    QColor border(255, 255, 255, hovered ? 46 : 24);
    QColor fg = DesignTokens::inkPrimary();

    if (m_accentAware) {
        const QString accent = property("accent").toString();
        if (accent == QLatin1String("green")) {
            bg = QColor(110, 219, 160, hovered ? 38 : 24);
            border = QColor(110, 219, 160, hovered ? 128 : 92);
            fg = QColor(QStringLiteral("#d1fae5"));
        } else if (accent == QLatin1String("blue")) {
            bg = QColor(124, 200, 255, hovered ? 38 : 24);
            border = QColor(124, 200, 255, hovered ? 128 : 92);
            fg = QColor(QStringLiteral("#dbeafe"));
        } else if (accent == QLatin1String("rose")) {
            bg = QColor(255, 82, 114, hovered ? 44 : 28);
            border = QColor(255, 107, 138, hovered ? 142 : 105);
            fg = QColor(QStringLiteral("#ffe4e6"));
        } else {
            fg = QColor(QStringLiteral("#e2e8f0"));
        }
    }
    if (isDown() && isEnabled()) bg = bg.lighter(115);

    const QRectF pill = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    const qreal rad = pill.height() * 0.5;
    QPainterPath path;
    path.addRoundedRect(pill, rad, rad);
    p.setPen(QPen(border, 1.0));
    p.setBrush(bg);
    p.drawPath(path);

    if (hasFocus() && isEnabled()) {
        p.setPen(QPen(DesignTokens::focusRing(), 1.35));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }

    p.setFont(font());
    p.setPen(fg);
    const QString label = text();
    const QFontMetricsF fm(font(), this);
    const qreal textW = label.isEmpty() ? 0.0 : fm.horizontalAdvance(label);
    const bool drawIcon = m_hasVectorIcon && toolButtonStyle() != Qt::ToolButtonTextOnly;
    const qreal iconSide = drawIcon ? qMin(qreal(m_iconPx), pill.height() - 10.0) : 0.0;
    const qreal gap = (drawIcon && !label.isEmpty()) ? 4.0 : 0.0;
    const qreal totalW = iconSide + gap + textW;
    const qreal startX = pill.center().x() - totalW * 0.5;
    const bool rtl = layoutDirection() == Qt::RightToLeft;

    if (drawIcon) {
        const qreal ix = rtl ? (startX + textW + gap) : startX;
        const QRectF iconRect(ix, pill.center().y() - iconSide * 0.5, iconSide, iconSide);
        FloatingIcons::draw(p, m_icon, iconRect, m_iconInk);
    }
    if (!label.isEmpty()) {
        const qreal tx = rtl ? startX : (startX + iconSide + gap);
        const QRectF textRect(tx, pill.top(), qMax(1.0, pill.right() - tx - 4.0), pill.height());
        p.drawText(drawIcon ? textRect : pill.adjusted(6.0, 0.0, -6.0, 0.0),
                   (drawIcon ? Qt::AlignLeft : Qt::AlignHCenter) | Qt::AlignVCenter | Qt::TextSingleLine,
                   label);
    }
}

SmoothCircleBadge::SmoothCircleBadge(QWidget *parent) : QLabel(parent)
{
    setAutoFillBackground(false);
    setStyleSheet(QStringLiteral("QLabel { background:transparent; border:none; }"));
}

void SmoothCircleBadge::setCircleVisual(FloatingIcons::Icon icon, const QColor &bg,
                                        const QColor &fg, const QColor &rim, int iconPx)
{
    m_hasVectorIcon = true;
    m_icon = icon;
    m_bg = bg;
    m_fg = fg;
    m_rim = rim;
    m_iconPx = iconPx;
    update();
}

void SmoothCircleBadge::paintEvent(QPaintEvent *e)
{
    if (!m_hasVectorIcon) {
        QLabel::paintEvent(e);
        return;
    }
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform, true);
    const qreal side = qMin(width(), height());
    const QRectF circle((width() - side) * 0.5 + 0.75,
                        (height() - side) * 0.5 + 0.75,
                        qMax(1.0, side - 1.5),
                        qMax(1.0, side - 1.5));
    p.setPen(QPen(m_rim, 1.0));
    p.setBrush(m_bg);
    p.drawEllipse(circle);

    const qreal iconSide = qMax(8.0, qMin(qreal(m_iconPx), side - 10.0));
    const QRectF iconRect(circle.center().x() - iconSide * 0.5,
                          circle.center().y() - iconSide * 0.5,
                          iconSide, iconSide);
    FloatingIcons::draw(p, m_icon, iconRect, m_fg);
}

SmoothStatusPill::SmoothStatusPill(QWidget *parent) : QLabel(parent)
{
    setAutoFillBackground(false);
    setErrorTone(false);
}

void SmoothStatusPill::setErrorTone(bool isError)
{
    m_error = isError;
    setStyleSheet(isError
        ? QStringLiteral("QLabel#floatingStatusPill { background:transparent; border:none;"
                         " color:#fda4af; padding:5px 14px; font-weight:600; }")
        : QStringLiteral("QLabel#floatingStatusPill { background:transparent; border:none;"
                         " color:#93d5ff; padding:5px 14px; font-weight:600; }"));
    update();
}

void SmoothStatusPill::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    const qreal rad = qMin(15.0, r.height() * 0.5);
    QPainterPath path;
    path.addRoundedRect(r, rad, rad);
    p.setBrush(m_error ? QColor(44, 16, 24, 242) : QColor(16, 22, 32, 236));
    p.setPen(QPen(m_error ? QColor(251, 113, 133, 138) : QColor(124, 200, 255, 110), 1.0));
    p.drawPath(path);
    p.end();
    QLabel::paintEvent(e);
}

void CrispCheckBox::paintEvent(QPaintEvent *e)
{
    QCheckBox::paintEvent(e);
    if (!isChecked()) return;
    QStyleOptionButton opt;
    initStyleOption(&opt);
    const QRectF r = style()->subElementRect(QStyle::SE_CheckBoxIndicator, &opt, this);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor(QStringLiteral("#ffffff")), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QPointF mid(r.left() + r.width() * 0.44, r.top() + r.height() * 0.72);
    p.drawLine(QPointF(r.left() + r.width() * 0.24, r.top() + r.height() * 0.52), mid);
    p.drawLine(mid, QPointF(r.left() + r.width() * 0.78, r.top() + r.height() * 0.30));
}

} // namespace UiKit
