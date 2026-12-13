#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "touchscroll.h"
#include <QApplication>
#include <QAbstractButton>
#include <QEvent>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

namespace SystemPopoverUi {
namespace {
void applyScaledFontNow(QWidget *widget, qreal factor, QFont::Weight weight)
{
    QFont f = QApplication::font();
    if (f.pointSizeF() > 0.0) {
        f.setPointSizeF(qMax(8.5, f.pointSizeF() * factor));
    } else if (f.pixelSize() > 0) {
        f.setPixelSize(qMax(10, qRound(f.pixelSize() * factor)));
    }
    if (weight != QFont::Normal) f.setWeight(weight);
    if (widget->font() != f) widget->setFont(f);
}

class RelativeFontBinding final : public QObject
{
public:
    RelativeFontBinding(QWidget *target, qreal factor, QFont::Weight weight)
        : QObject(target), m_target(target), m_factor(factor), m_weight(weight)
    {
        if (qApp) qApp->installEventFilter(this);
        applyScaledFontNow(target, factor, weight);
    }
    void updateSpec(qreal factor, QFont::Weight weight)
    {
        m_factor = factor;
        m_weight = weight;
        if (m_target) applyScaledFontNow(m_target, m_factor, m_weight);
    }
protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::ApplicationFontChange && m_target)
            applyScaledFontNow(m_target, m_factor, m_weight);
        return false;
    }
private:
    QWidget *m_target;
    qreal m_factor;
    QFont::Weight m_weight;
};
} // namespace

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
        p.setPen(QPen(QColor(124, 200, 255, 220), 1.35));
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
    QColor fg(QStringLiteral("#f2f6fc"));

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
        p.setPen(QPen(QColor(124, 200, 255, 220), 1.35));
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

QToolButton *makeHeaderButton(QWidget *parent, const QString &objName, FloatingIcons::Icon icon,
                              const QColor &ink, const QString &tip)
{
    auto *b = new SmoothCircleButton(parent);
    b->setObjectName(objName);
    if (objName == QLatin1String("hdrOrbSettingsBtn")) {
        b->setCircleColors(QColor(56, 189, 248, 22), QColor(125, 211, 252, 82),
                           QColor(56, 189, 248, 46), QColor(125, 211, 252, 150));
    } else if (objName == QLatin1String("hdrDangerBtn")) {
        b->setCircleColors(QColor(244, 63, 94, 24), QColor(251, 113, 133, 88),
                           QColor(244, 63, 94, 58), QColor(251, 113, 133, 155));
    } else {
        b->setCircleColors(QColor(255, 255, 255, 11), QColor(255, 255, 255, 24),
                           QColor(255, 255, 255, 24), QColor(255, 255, 255, 48));
        b->setSupportsUnread(true);
    }
    b->setVectorIcon(icon, ink, 16);
    b->setToolTip(tip);
    const int dim = qMax(32, AdaptiveUi::minControlHeight(b->font(), 8));
    b->setMinimumSize(dim, dim);
    AdaptiveUi::fitButton(b);
    b->setAccessibleName(tip);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

void applyFontScale(QWidget *widget, qreal factor, QFont::Weight weight)
{
    if (!widget) return;
    for (QObject *child : widget->children()) {
        if (auto *existing = dynamic_cast<RelativeFontBinding *>(child)) {
            existing->updateSpec(factor, weight);
            return;
        }
    }
    new RelativeFontBinding(widget, factor, weight);
}

QWidget *makeIosSwitchCard(QWidget *parent, const QString &label, IosToggleSwitch **outToggle,
                           const QColor &onColor)
{
    auto *card = new QWidget(parent);
    card->setObjectName(QStringLiteral("bentoGroup"));
    card->setMinimumHeight(AdaptiveUi::minControlHeight(card->font(), 16));
    auto *hl = new QHBoxLayout(card);
    hl->setContentsMargins(12, 6, 10, 6);
    hl->setSpacing(8);
    auto *lbl = new QLabel(label, card);
    lbl->setObjectName(QStringLiteral("rowTitle"));
    AdaptiveUi::configureWrapLabel(lbl);
    hl->addWidget(lbl, 1);
    auto *sw = new IosToggleSwitch(card);
    sw->setOnColor(onColor);
    sw->setAccessibleName(label);
    lbl->setBuddy(sw);
    hl->addWidget(sw);
    if (outToggle) *outToggle = sw;
    return card;
}

void clearLayout(QLayout *layout)
{
    if (!layout) return;
    while (QLayoutItem *it = layout->takeAt(0)) {
        if (QWidget *w = it->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete it;
    }
}

void repolish(QWidget *w)
{
    if (!w || !w->style()) return;
    w->style()->unpolish(w);
    w->style()->polish(w);
}

QScrollArea *makeTouchScrollArea(QWidget *parent, QVBoxLayout **outInnerLayout)
{
    auto *scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setMinimumSize(0, 120);
    scroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { width: 5px; background: transparent; margin: 2px 0; }"
        "QScrollBar::handle:vertical { background: rgba(255,255,255,46); border-radius: 2px; min-height: 24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"));
    auto *container = new QWidget(scroll);
    container->setObjectName(QStringLiteral("systemPopoverListContent"));
    container->setStyleSheet(QStringLiteral("QWidget#systemPopoverListContent { background: transparent; }"));
    auto *vbox = new QVBoxLayout(container);
    vbox->setContentsMargins(0, 2, 4, 2);
    vbox->setSpacing(6);
    scroll->setWidget(container);
    // setWidget() enables autoFillBackground on its content widget.
    scroll->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    container->setAutoFillBackground(false);
    vbox->setSizeConstraint(QLayout::SetMinAndMaxSize);
    TouchScrollController::install(scroll);
    if (outInnerLayout) *outInnerLayout = vbox;
    return scroll;
}

void attachTouchScroll(QLayout *innerLayout, QWidget *row)
{
    if (!innerLayout || !row) return;
    QWidget *p = innerLayout->parentWidget();
    while (p) {
        if (auto *sa = qobject_cast<QScrollArea *>(p)) {
            if (auto *ctrl = TouchScrollController::install(sa))
                ctrl->attachWidget(row);
            return;
        }
        p = p->parentWidget();
    }
}

void styleCircleBadge(QLabel *badge, FloatingIcons::Icon icon, const QColor &bg, const QColor &fg,
                      int size, const QColor &rimColor)
{
    if (!badge) return;
    badge->setFixedSize(size, size);
    badge->setAlignment(Qt::AlignCenter);
    if (auto *smooth = dynamic_cast<SmoothCircleBadge *>(badge)) {
        smooth->setCircleVisual(icon, bg, fg, rimColor, size - 13);
        return;
    }
    badge->setPixmap(FloatingIcons::make(icon, fg, size - 14).pixmap(size - 14, size - 14));
    badge->setStyleSheet(QStringLiteral("background:%1; border-radius:%2px; border:1px solid %3;")
                             .arg(bg.name(QColor::HexArgb))
                             .arg(size / 2)
                             .arg(rimColor.name(QColor::HexArgb)));
}

void styleCircleOrbBtn(QToolButton *btn, FloatingIcons::Icon icon, const QColor &bg, const QColor &fg,
                       bool active, int size)
{
    if (!btn) return;
    size = qMax(size, AdaptiveUi::minControlHeight(btn->font()));
    btn->setFixedSize(size, size);
    const QColor rim = active
        ? QColor(qMin(255, bg.red() + 68), qMin(255, bg.green() + 68), qMin(255, bg.blue() + 68), 148)
        : QColor(255, 255, 255, 24);
    if (auto *smooth = dynamic_cast<SmoothCircleButton *>(btn)) {
        const QColor hoverBg(qMin(255, bg.red() + 18), qMin(255, bg.green() + 18),
                             qMin(255, bg.blue() + 18), qMin(255, bg.alpha() + 24));
        smooth->setCircleColors(bg, rim, hoverBg, QColor(255, 255, 255, 130));
        smooth->setVectorIcon(icon, fg, size - 14);
        // Preserve bg hex in styleSheet comment for style introspection tests without drawing QSS borders.
        smooth->setStyleSheet(QStringLiteral("/* %1 */ QToolButton { background:transparent; border:none; }")
                                  .arg(bg.name(QColor::HexArgb)));
        return;
    }
    btn->setIcon(FloatingIcons::make(icon, fg, size - 14));
    btn->setIconSize(QSize(size - 14, size - 14));
    btn->setStyleSheet(QStringLiteral(
                           "QToolButton { background:%1; border-radius:%2px; border:1px solid %3; }"
                           "QToolButton:hover { border:1px solid rgba(255,255,255,125); }")
                           .arg(bg.name(QColor::HexArgb))
                           .arg(size / 2)
                           .arg(rim.name(QColor::HexArgb)));
}

void setStatusText(QLabel *label, const QString &text)
{
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    // This field may have displayed a longer user-supplied value in its prior state.
    if (!label->wordWrap()) {
        label->setToolTip({});
        label->setAccessibleName({});
        AdaptiveUi::configureWrapLabel(label);
    }
}

void setDataButtonText(QAbstractButton *button, const QString &text)
{
    // Keep the data in a real label so its width follows the viewport. The
    // enclosing button remains the sole action, with the complete accessible name.
    if (auto *existing = button->findChild<QLabel *>(QStringLiteral("adaptiveDataText"), Qt::FindDirectChildrenOnly)) {
        existing->setProperty("systemPopoverDataLabel", true);
        AdaptiveUi::configureElidedDataLabel(existing, text);
        button->setAccessibleName(text);
        button->setToolTip(text);
        return;
    }
    auto *label = new QLabel(button);
    label->setObjectName(QStringLiteral("adaptiveDataText"));
    label->setProperty("systemPopoverDataLabel", true);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    AdaptiveUi::configureElidedDataLabel(label, text);
    auto *row = new QHBoxLayout(button);
    row->setContentsMargins(10, 8, 10, 8);
    row->addWidget(label);
    button->setAccessibleName(text);
    button->setToolTip(text);
    button->setMinimumWidth(0);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    button->setMinimumHeight(AdaptiveUi::minControlHeight(button->font(), 20));
}

void fitPageControls(QWidget *page)
{
    for (auto *label : page->findChildren<QLabel *>()) {
        const QString name = label->objectName();
        if (name == QLatin1String("ccTitle"))
            applyFontScale(label, 1.10, QFont::Bold);
        else if (name == QLatin1String("rowTitle"))
            applyFontScale(label, 1.00, QFont::DemiBold);
        else if (name == QLatin1String("rowSub") || name == QLatin1String("ccSub")
                 || name == QLatin1String("ccMeta") || name == QLatin1String("sliderTag")
                 || name == QLatin1String("tailscaleHomeSummary")
                 || name == QLatin1String("tailscaleIp")
                 || name == QLatin1String("tailscaleTailnet")
                 || name == QLatin1String("tailscaleCurrentExit")
                 || name == QLatin1String("tailscaleLanHint")
                 || name == QLatin1String("tailscalePeersSummary"))
            applyFontScale(label, 0.86, QFont::Normal);
    }
    for (auto *button : page->findChildren<QAbstractButton *>()) {
        if (auto *tool = qobject_cast<QToolButton *>(button);
            tool && !tool->text().isEmpty() && tool->toolButtonStyle() != Qt::ToolButtonTextUnderIcon) {
            tool->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        }
        if (!button->layout()) AdaptiveUi::fitButton(button);
    }
    for (auto *label : page->findChildren<QLabel *>()) {
        // Empty icon placeholders must retain their fixed badge geometry.
        // Empty dynamic text labels are configured by their data setters later.
        if (!label->pixmap().isNull() || label->text().isEmpty()) continue;
        // Descriptive (or sensitive) tooltips are never a source of visible data.
        // Only explicit data setters may install the elision binding.
        if (!label->property("systemPopoverDataLabel").toBool())
            AdaptiveUi::configureWrapLabel(label);
        // Ignored drops the size hint entirely in forms and nested button rows.
        QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        policy.setHeightForWidth(label->wordWrap());
        label->setSizePolicy(policy);
    }
    for (auto *edit : page->findChildren<QLineEdit *>()) {
        edit->setMinimumWidth(0);
        edit->setMinimumHeight(AdaptiveUi::minControlHeight(edit->font(), 16));
    }
}

QWidget *scrollablePage(QWidget *page, std::function<void()> onSwipeBack)
{
    fitPageControls(page);
    auto *scroll = new QScrollArea(page->parentWidget());
    scroll->setObjectName(QStringLiteral("adaptiveSystemPageScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setMinimumSize(0, 0);
    scroll->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral(
        "QScrollArea { background:transparent; border:none; }"
        "QScrollBar:vertical { width:5px; background:transparent; margin:2px 0; }"
        "QScrollBar::handle:vertical { background:rgba(255,255,255,46); border-radius:2px; min-height:24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }"));
    page->setMinimumWidth(0);
    page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    scroll->setWidget(page);
    scroll->setAutoFillBackground(false);
    scroll->viewport()->setAutoFillBackground(false);
    page->setAutoFillBackground(false);
    if (auto *ts = TouchScrollController::install(scroll); ts && onSwipeBack) {
        ts->onHorizontalSwipe = [cb = std::move(onSwipeBack)](int d) {
            if (d < 0) cb();
        };
    }
    return scroll;
}

} // namespace SystemPopoverUi
