#include "adaptive_ui.h"
#include <QAbstractButton>
#include <QAction>
#include <QEvent>
#include <QMenu>
#include <QPointer>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <algorithm>
#include <limits>

namespace AdaptiveUi {
namespace {
int dimension(qint64 value)
{
    return int(std::clamp<qint64>(value, 0, std::numeric_limits<int>::max()));
}
QSize buttonSize(QAbstractButton *button)
{
    return button->sizeHint().expandedTo(button->minimumSize());
}
bool metricEvent(QEvent::Type type)
{
    return type == QEvent::FontChange || type == QEvent::ApplicationFontChange
        || type == QEvent::StyleChange || type == QEvent::LanguageChange
        || type == QEvent::LayoutDirectionChange || type == QEvent::ScreenChangeInternal
        || type == QEvent::DevicePixelRatioChange || type == QEvent::PolishRequest;
}
}

struct AdaptiveOverflowBar::Private
{
    struct Entry {
        QPointer<QAbstractButton> button;
        QAction *action = nullptr;
        int priority = 0;
        bool requested = true;
        bool overflow = false;
    };
    QList<Entry> entries;
    QToolButton *more;
    QMenu *menu;
    int gap = 6;
    bool pending = false, refreshing = false;
    QSize lastHint;
};
AdaptiveOverflowBar::AdaptiveOverflowBar(QWidget *parent, const QString &moreActionsText)
    : QWidget(parent), d(new Private)
{
    d->more = new QToolButton(this);
    d->more->setText(QStringLiteral("⋯"));
    const QString menuName = moreActionsText.isEmpty() ? tr("More actions") : moreActionsText;
    d->more->setAccessibleName(menuName);
    d->more->setToolTip(menuName);
    d->menu = new QMenu(d->more);
    d->more->setMenu(d->menu);
    d->more->setPopupMode(QToolButton::InstantPopup);
    d->more->setMinimumSize(24, 26);
    fitButton(d->more);
    d->more->hide();
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(d->menu, &QMenu::aboutToShow, this, [this] { refresh(); });
}
AdaptiveOverflowBar::~AdaptiveOverflowBar()
{
    // QWidget destroys its children after our private state has gone away.
    for (const auto &entry : d->entries) {
        if (!entry.button) continue;
        entry.button->removeEventFilter(this);
        disconnect(entry.button, nullptr, this, nullptr);
    }
}
void AdaptiveOverflowBar::addButton(QAbstractButton *button, int priority)
{
    if (!button) return;
    for (auto &entry : d->entries) {
        if (entry.button == button) { entry.priority = priority; schedule(); return; }
    }
    const bool requested = !(button->testAttribute(Qt::WA_WState_ExplicitShowHide) && button->isHidden());
    button->setParent(this);
    fitButton(button);
    auto *action = new QAction(d->menu);
    d->menu->addAction(action);
    d->entries.append({button, action, priority, requested, false});
    button->installEventFilter(this);
    connect(button, &QAbstractButton::toggled, this, [this] { schedule(); });
    connect(button, &QAbstractButton::clicked, this, [this] { schedule(); });
    connect(button, &QObject::destroyed, this, [this] { schedule(); });
    connect(action, &QAction::triggered, this, [this, target = QPointer<QAbstractButton>(button)] {
        const QPointer<AdaptiveOverflowBar> guard(this);
        if (target && target->isEnabled()) target->click();
        if (guard) guard->schedule();
    });
    schedule();
}
void AdaptiveOverflowBar::setButtonVisible(QAbstractButton *button, bool visible)
{
    for (auto &entry : d->entries) {
        if (entry.button != button) continue;
        entry.requested = visible;
        // Hide synchronously: the parent's first show may precede our queued
        // refresh and must not expose an action excluded during construction.
        if (!visible) {
            button->hide();
            entry.action->setVisible(false);
        }
        schedule();
        return;
    }
}
void AdaptiveOverflowBar::setSpacing(int spacing)
{
    const int clamped = std::max(0, spacing);
    if (d->gap == clamped) return;
    d->gap = clamped;
    schedule();
}
QSize AdaptiveOverflowBar::sizeHint() const
{
    qint64 width = 0;
    int height = 0;
    int count = 0;
    for (const auto &entry : d->entries) {
        if (!entry.button || !entry.requested) continue;
        const QSize size = buttonSize(entry.button);
        width += size.width();
        height = std::max(height, size.height());
        ++count;
    }
    if (count) height = std::max(height, buttonSize(d->more).height());
    const auto margins = contentsMargins();
    return QSize(dimension(width + qint64(std::max(0, count - 1)) * d->gap + margins.left() + margins.right()),
                 dimension(qint64(height) + margins.top() + margins.bottom()));
}
QSize AdaptiveOverflowBar::minimumSizeHint() const
{
    const auto margins = contentsMargins();
    return QSize(dimension(qint64(buttonSize(d->more).width()) + margins.left() + margins.right()), sizeHint().height());
}
void AdaptiveOverflowBar::schedule()
{
    if (d->pending || d->refreshing) return;
    d->pending = true;
    QTimer::singleShot(0, this, [this] { d->pending = false; refresh(); });
}
void AdaptiveOverflowBar::refresh()
{
    if (d->refreshing) return;
    d->refreshing = true;
    for (qsizetype i = d->entries.size(); i-- > 0;) {
        if (!d->entries[i].button) { delete d->entries[i].action; d->entries.removeAt(i); }
    }
    const QRect area = contentsRect();
    fitButton(d->more);
    QList<int> order;
    qint64 total = 0;
    for (int i = 0; i < d->entries.size(); ++i) {
        auto &entry = d->entries[i];
        fitButton(entry.button);
        entry.overflow = false;
        if (entry.requested) {
            order.append(i);
            total += qint64(buttonSize(entry.button).width()) + (order.size() > 1 ? d->gap : 0);
        }
    }
    const bool needsMenu = total > std::max(0, area.width());
    std::stable_sort(order.begin(), order.end(), [this](int a, int b) {
        return d->entries[a].priority > d->entries[b].priority;
    });
    qint64 remaining = std::max<qint64>(0, qint64(area.width())
        - (needsMenu ? qint64(buttonSize(d->more).width()) + d->gap : 0));
    bool first = true;
    for (int index : order) {
        auto &entry = d->entries[index];
        const qint64 required = qint64(buttonSize(entry.button).width()) + (first ? 0 : d->gap);
        entry.overflow = needsMenu && required > remaining;
        if (!entry.overflow) { remaining -= required; first = false; }
    }
    int x = area.left();
    for (auto &entry : d->entries) {
        auto *button = entry.button.data();
        const bool visible = entry.requested && !entry.overflow;
        button->setVisible(visible);
        QString actionText = button->text();
        if (actionText.isEmpty()) actionText = button->accessibleName();
        if (actionText.isEmpty()) actionText = button->toolTip();
        entry.action->setText(actionText);
        entry.action->setIcon(button->icon());
        entry.action->setEnabled(button->isEnabled());
        entry.action->setCheckable(button->isCheckable());
        entry.action->setChecked(button->isChecked());
        entry.action->setToolTip(button->toolTip());
        entry.action->setVisible(entry.requested && entry.overflow);
        if (!visible) continue;
        const QSize size = buttonSize(button);
        button->setGeometry(QStyle::visualRect(layoutDirection(), area,
            QRect(x, area.y(), size.width(), std::max(area.height(), size.height()))));
        x += size.width() + d->gap;
    }
    d->more->setVisible(needsMenu);
    if (needsMenu) {
        const QSize size = buttonSize(d->more);
        d->more->setGeometry(QStyle::visualRect(layoutDirection(), area,
            QRect(area.right() - size.width() + 1, area.y(), size.width(), std::max(area.height(), size.height()))));
    }
    d->refreshing = false;
    const QSize hint = sizeHint();
    if (hint != d->lastHint) {
        d->lastHint = hint;
        updateGeometry();
    }
}
bool AdaptiveOverflowBar::event(QEvent *event)
{
    if (metricEvent(event->type()) || event->type() == QEvent::Resize
        || event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show) schedule();
    return QWidget::event(event);
}
bool AdaptiveOverflowBar::eventFilter(QObject *object, QEvent *event)
{
    if (!d->refreshing) {
        for (auto &entry : d->entries) {
            if (entry.button != object) continue;
            // Show/Hide also arrive when an ancestor changes visibility. Only
            // the ToParent events express an external button show/hide request.
            if (event->type() == QEvent::HideToParent)
                entry.requested = !entry.button->isHidden();
            if (event->type() == QEvent::ShowToParent)
                entry.requested = true;
        }
        if (metricEvent(event->type()) || event->type() == QEvent::Hide
            || event->type() == QEvent::Show || event->type() == QEvent::ShowToParent
            || event->type() == QEvent::HideToParent || event->type() == QEvent::EnabledChange
            || event->type() == QEvent::LayoutRequest
            || event->type() == QEvent::DynamicPropertyChange) schedule();
    }
    return QWidget::eventFilter(object, event);
}
} // namespace AdaptiveUi
