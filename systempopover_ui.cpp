#include "systempopover_ui.h"
#include "systempopover_widgets.h"
#include "touchscroll.h"
#include <QApplication>
#include <QAbstractButton>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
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

QToolButton *makeHeaderButton(QWidget *parent, const QString &objName, FloatingIcons::Icon icon,
                              const QColor &ink, const QString &tip)
{
    auto *b = new QToolButton(parent);
    b->setObjectName(objName);
    b->setIcon(FloatingIcons::make(icon, ink, 16));
    b->setIconSize(QSize(16, 16));
    b->setToolTip(tip);
    const int dim = qMax(32, AdaptiveUi::minControlHeight(b->font(), 8));
    b->setMinimumSize(dim, dim);
    AdaptiveUi::fitButton(b);
    b->setAccessibleName(tip);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QToolButton *makeDockButton(QWidget *parent, const QString &objName, FloatingIcons::Icon icon,
                            const QColor &ink, const QString &label, const QString &tip)
{
    auto *b = new QToolButton(parent);
    b->setObjectName(objName);
    b->setIcon(FloatingIcons::make(icon, ink, 16));
    b->setIconSize(QSize(16, 16));
    b->setText(label);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setToolTip(tip);
    b->setAccessibleName(label);
    b->setAccessibleDescription(tip);
    applyFontScale(b, 0.94, QFont::DemiBold);
    b->setMinimumHeight(qMax(38, AdaptiveUi::minControlHeight(b->font(), 14)));
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    AdaptiveUi::fitButton(b);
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
    btn->setIcon(FloatingIcons::make(icon, fg, size - 14));
    btn->setIconSize(QSize(size - 14, size - 14));
    const QString rim = active
        ? QColor(qMin(255, bg.red() + 68), qMin(255, bg.green() + 68), qMin(255, bg.blue() + 68), 148).name(QColor::HexArgb)
        : QStringLiteral("rgba(255,255,255,24)");
    btn->setStyleSheet(QStringLiteral(
                           "QToolButton { background:%1; border-radius:%2px; border:1px solid %3; }"
                           "QToolButton:hover { border:1px solid rgba(255,255,255,125); }")
                           .arg(bg.name(QColor::HexArgb))
                           .arg(size / 2)
                           .arg(rim));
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
