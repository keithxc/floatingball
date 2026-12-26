#include "systempopover_displays.h"
#include "systempopover.h"
#include "systempopover_widgets.h"
#include "adaptive_ui.h"
#include "desktopactions.h"
#include "uilanguage.h"
#include <QEvent>
#include <QGuiApplication>
#include <QLabel>
#include <QLayout>
#include <QMouseEvent>
#include <QTimer>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <utility>

namespace {
QString percentText(int percent) { return QStringLiteral("%1%").arg(percent); }
QString displayName(const DisplayBrightnessInfo &info)
{
    return info.name.trimmed().isEmpty() ? UiLanguage::text("显示器") : info.name;
}

// Equal-width cards: three at normal width, then two or one as fonts/space grow.
// Wrapped labels contribute their actual height at the assigned column width.
class DisplayCardsLayout final : public QLayout
{
public:
    explicit DisplayCardsLayout(QWidget *parent) : QLayout(parent)
    { setContentsMargins(0, 0, 0, 0); setSpacing(10); }
    ~DisplayCardsLayout() override { while (auto *item = takeAt(0)) delete item; }
    void addItem(QLayoutItem *item) override { m_items.append(item); invalidate(); }
    int count() const override { return int(m_items.size()); }
    QLayoutItem *itemAt(int index) const override { return m_items.value(index); }
    QLayoutItem *takeAt(int index) override
    {
        if (index < 0 || index >= count()) return nullptr;
        auto *item = m_items.takeAt(index);
        invalidate();
        return item;
    }
    QSize minimumSize() const override
    {
        int width = 0;
        for (auto *item : m_items) width = qMax(width, item->minimumSize().width());
        return QSize(width, 0);
    }
    QSize sizeHint() const override { return QSize(440, heightForWidth(440)); }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(QRect(0, 0, width, 0), false); }
    void setGeometry(const QRect &rect) override { QLayout::setGeometry(rect); arrange(rect, true); }
private:
    int arrange(const QRect &rect, bool apply) const
    {
        if (m_items.isEmpty()) return 0;
        int minimum = 110;
        for (auto *item : m_items) {
            const auto *w = item->widget();
            minimum = qMax(minimum, qMax(item->minimumSize().width(),
                w ? w->fontMetrics().horizontalAdvance(QStringLiteral("100%")) + 62 : 0));
        }
        const int columns = qBound(1, (rect.width() + spacing()) / (minimum + spacing()), 3);
        const int width = qMax(0, (rect.width() - (columns - 1) * spacing()) / columns);
        int y = 0;
        for (int first = 0; first < count(); first += columns) {
            int height = 0;
            for (int i = first; i < qMin(first + columns, count()); ++i) {
                auto *item = itemAt(i);
                height = qMax(height, qMax(item->minimumSize().height(),
                    item->hasHeightForWidth() ? item->heightForWidth(width) : item->sizeHint().height()));
            }
            if (apply) {
                for (int i = first; i < qMin(first + columns, count()); ++i) {
                    const QRect logical(rect.x() + (i - first) * (width + spacing()), rect.y() + y, width, height);
                    itemAt(i)->setGeometry(QStyle::visualRect(parentWidget()->layoutDirection(),
                        QRect(rect.x(), rect.y(), rect.width(), height), logical));
                }
            }
            y += height + spacing();
        }
        return qMax(0, y - spacing());
    }
    QList<QLayoutItem *> m_items;
};
} // namespace

DisplayBrightnessState::DisplayBrightnessState(QObject *parent) : QObject(parent) {}

bool DisplayBrightnessState::usable(const DisplayBrightnessInfo &info) const
{
    return !info.id.isEmpty() && info.controllable && info.percent >= 0 && info.percent <= 100;
}

void DisplayBrightnessState::watch(CapsuleSlider *slider)
{
    slider->installEventFilter(this);
    connect(slider, &QObject::destroyed, this, [this, slider] { m_pressed.remove(slider); });
}

bool DisplayBrightnessState::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        m_pressed.insert(object);
    } else if ((event->type() == QEvent::MouseButtonRelease &&
                static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) ||
               event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide) {
        m_pressed.remove(object);
        // Run after CapsuleSlider has finished dispatching release/icon activation.
        QTimer::singleShot(0, this, [this] {
            if (!m_pressed.isEmpty()) return;
            if (m_deferredRead) {
                auto apply = std::move(m_deferredRead);
                m_deferredRead = {};
                apply();
            }
        });
    }
    return QObject::eventFilter(object, event);
}

void DisplayBrightnessState::attachHome(CapsuleSlider *slider, QWidget *fallback, QToolButton *entry)
{
    m_home = slider;
    m_fallback = fallback;
    m_entry = entry;
    watch(slider);
    slider->onValueChanged = [this](int percent) { edit(m_homeId, percent); };
    connect(entry, &QToolButton::clicked, this, [this] {
        const auto open = onOpenPage;
        if (open) open();
    });
    // The icon is an action only when the visible display-count entry is present.
    // render() installs/removes onIconTapped as capability changes.
}

QString DisplayBrightnessState::representativeId() const
{
    QString first;
    for (const auto &id : m_order) {
        const auto &info = m_displays[id].info;
        if (!usable(info)) continue;
        if (info.isPrimary) return id;
        if (first.isEmpty()) first = id;
    }
    return first;
}

void DisplayBrightnessState::refresh()
{
    if (QGuiApplication::platformName() == QLatin1String("offscreen") &&
        !DesktopActions::hasDisplayBrightnessBackendForTesting()) return;
    const quint64 sequence = ++m_querySequence;
    QHash<QString, quint64> revisions;
    for (auto it = m_displays.cbegin(); it != m_displays.cend(); ++it)
        revisions.insert(it.key(), it->revision);
    QPointer<DisplayBrightnessState> self(this);
    DesktopActions::queryDisplaysBrightness([self, sequence, revisions](const QList<DisplayBrightnessInfo> &displays) {
        if (self) self->accept(sequence, revisions, displays);
    });
}

bool DisplayBrightnessState::hasPendingBrightnessWrites() const
{
    for (auto it = m_displays.cbegin(); it != m_displays.cend(); ++it)
        if (it->timer && it->timer->isActive()) return true;
    return false;
}

void DisplayBrightnessState::accept(quint64 sequence, const QHash<QString, quint64> &revisions,
                                    const QList<DisplayBrightnessInfo> &displays)
{
    if (sequence != m_querySequence) return;
    // Revoke unsafe targets immediately, even while deferring visual hotplug changes.
    QHash<QString, int> counts;
    QSet<QString> validIds;
    for (const auto &info : displays) if (!info.id.isEmpty()) ++counts[info.id];
    for (const auto &info : displays)
        if (counts.value(info.id) == 1 && usable(info)) validIds.insert(info.id);
    for (auto it = m_displays.begin(); it != m_displays.end(); ++it) {
        if (!validIds.contains(it.key())) {
            m_blockedIds.insert(it.key());
            it->timer->stop();
        } else {
            m_blockedIds.remove(it.key());
        }
    }
    if (!m_pressed.isEmpty()) {
        m_deferredRead = [this, sequence, revisions, displays] { accept(sequence, revisions, displays); };
        return;
    }
    m_deferredRead = {};
    QStringList order;
    for (auto info : displays) {
        // Ambiguous IDs fail closed; never address an arbitrary physical display.
        if (info.id.isEmpty() || counts.value(info.id) != 1) continue;
        order.append(info.id);
        if (info.percent < 0 || info.percent > 100) info.controllable = false;
        auto it = m_displays.find(info.id);
        if (it == m_displays.end()) {
            Display display;
            display.info = info;
            display.revision = ++m_nextRevision;
            display.timer = new QTimer(this);
            display.timer->setSingleShot(true);
            display.timer->setInterval(75);
            const QString id = info.id;
            connect(display.timer, &QTimer::timeout, this, [this, id] {
                auto current = m_displays.find(id);
                if (current == m_displays.end() || m_blockedIds.contains(id) || !usable(current->info)) return;
                current->revision = ++m_nextRevision; // Reject reads started before this write.
                DesktopActions::setDisplayBrightness(id, current->info.percent);
            });
            m_displays.insert(id, display);
        } else {
            // Metadata/capability may change, but old reads cannot undo a local edit.
            if (it->revision != revisions.value(info.id) || it->timer->isActive())
                info.percent = it->info.percent;
            it->info = info;
            if (!usable(info)) it->timer->stop();
        }
    }
    for (auto it = m_displays.begin(); it != m_displays.end();) {
        if (order.contains(it.key())) { ++it; continue; }
        it->timer->stop();
        it->timer->deleteLater();
        if (it->card) { m_cards->removeWidget(it->card); delete it->card.data(); }
        m_blockedIds.remove(it.key());
        it = m_displays.erase(it);
    }
    m_order = order;
    m_hasModel = true;
    render();
    publishTelemetry();
}

void DisplayBrightnessState::edit(const QString &id, int percent)
{
    auto it = m_displays.find(id);
    if (it == m_displays.end() || m_blockedIds.contains(id) || !usable(it->info)) return;
    it->info.percent = qBound(0, percent, 100);
    it->revision = ++m_nextRevision;
    it->timer->start();
    // No rebuilding, relayout or retargeting while the user is interacting.
    const auto text = percentText(it->info.percent);
    if (it->slider) { it->slider->setValue(it->info.percent); it->slider->setBadgeText(text); }
    if (id == m_homeId && m_home) { m_home->setValue(it->info.percent); m_home->setBadgeText(text); }
    if (id == representativeId()) publishTelemetry(true);
}

void DisplayBrightnessState::publishTelemetry(bool userEdit)
{
    const QString id = representativeId();
    const bool available = !id.isEmpty();
    const int percent = available ? m_displays[id].info.percent : -1;
    if (!m_hasTelemetry || userEdit || percent != m_lastTelemetry || available != m_lastAvailable) {
        m_hasTelemetry = true;
        m_lastTelemetry = percent;
        m_lastAvailable = available;
        const auto notify = onTelemetry; // Notification may synchronously delete the popover.
        if (notify) notify(percent, available);
    }
}

QWidget *DisplayBrightnessState::buildPage(QWidget *parent)
{
    auto *page = new QWidget(parent);
    page->setObjectName(QStringLiteral("displayPage"));
    page->setAccessibleName(UiLanguage::text("显示器亮度"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    m_summary = new QLabel(UiLanguage::text("每台显示器，独立调节"), page);
    m_summary->setObjectName(QStringLiteral("rowSub"));
    AdaptiveUi::configureWrapLabel(m_summary);
    layout->addWidget(m_summary);
    m_empty = new QLabel(UiLanguage::text("尚未发现可用的显示器信息，请刷新重试"), page);
    m_empty->setObjectName(QStringLiteral("rowSub"));
    AdaptiveUi::configureWrapLabel(m_empty);
    layout->addWidget(m_empty);
    auto *host = new QWidget(page);
    m_cards = new DisplayCardsLayout(host);
    layout->addWidget(host);
    layout->addStretch();
    m_page = page;
    render();
    return page;
}

void DisplayBrightnessState::renderCard(Display &display)
{
    if (!m_page) return;
    const auto &info = display.info;
    if (!display.card) {
        auto *card = new QWidget(m_page);
        card->setObjectName(QStringLiteral("displayBrightnessCard"));
        card->setProperty("displayId", info.id);
        card->setStyleSheet(QStringLiteral(
            "QWidget#displayBrightnessCard { background:rgba(255,255,255,10);"
            "border:1px solid rgba(255,255,255,22); border-radius:16px; }"));
        card->setMinimumWidth(0);
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(10, 12, 10, 12);
        layout->setSpacing(7);
        display.card = card;
        display.name = new QLabel(card);
        display.name->setObjectName(QStringLiteral("rowTitle"));
        AdaptiveUi::configureElidedDataLabel(display.name, displayName(info));
        layout->addWidget(display.name);
        display.badges = new QLabel(card);
        display.badges->setObjectName(QStringLiteral("rowSub"));
        AdaptiveUi::configureWrapLabel(display.badges);
        layout->addWidget(display.badges);
        display.unsupported = new QLabel(UiLanguage::text("此显示器暂不支持亮度调节"), card);
        display.unsupported->setObjectName(QStringLiteral("rowSub"));
        AdaptiveUi::configureWrapLabel(display.unsupported, 4);
        layout->addWidget(display.unsupported);
        m_cards->addWidget(card);
    }
    const bool controllable = usable(info);
    AdaptiveUi::configureElidedDataLabel(display.name, displayName(info));
    display.name->setToolTip(displayName(info));
    display.card->setAccessibleName(displayName(info));
    QStringList badges;
    if (info.isPrimary) badges.append(UiLanguage::text("主显示器"));
    if (info.isBuiltIn) badges.append(UiLanguage::text("内置"));
    display.badges->setText(badges.join(QStringLiteral(" · ")));
    display.badges->setVisible(!badges.isEmpty());
    display.unsupported->setVisible(!controllable);
    if (controllable && !display.slider) {
        auto *slider = new CapsuleSlider(FloatingIcons::Sun, QColor(232, 238, 248), QColor("#fde68a"), display.card);
        slider->setObjectName(QStringLiteral("displayBrightnessSlider"));
        slider->setProperty("displayId", info.id);
        slider->setRange(0, 100);
        slider->setMinimumHeight(qMax(150, slider->fontMetrics().height() * 8));
        slider->setAccessibleDescription(UiLanguage::text("使用方向键调节，Home 和 End 跳到两端"));
        slider->setToolTip(UiLanguage::text("上下拖动或滚轮调节此显示器的亮度"));
        const QString id = info.id;
        slider->onValueChanged = [this, id](int percent) { edit(id, percent); };
        watch(slider);
        display.card->layout()->addWidget(slider);
        display.slider = slider;
    } else if (!controllable && display.slider) {
        delete display.slider.data(); // No slider is exposed for unsupported hardware.
    }
    if (display.slider) {
        display.slider->setAccessibleName(UiLanguage::text("%1亮度").arg(displayName(info)));
        display.slider->setValue(info.percent);
        display.slider->setBadgeText(percentText(info.percent));
    }
}

void DisplayBrightnessState::render()
{
    m_homeId = representativeId();
    const bool available = !m_homeId.isEmpty();
    const bool multiple = m_order.size() >= 2 && available;
    if (m_home && m_hasModel) {
        m_home->parentWidget()->setVisible(available);
        m_home->setProperty("displayId", m_homeId);
        m_home->setProperty("opensDisplayPage", multiple);
        m_home->setVisible(available);
        m_home->setEnabled(available);
        m_home->onIconTapped = multiple ? std::function<void()>([this] { const auto open = onOpenPage; if (open) open(); })
                                       : std::function<void()>();
        m_home->setAccessibleDescription(multiple
            ? UiLanguage::text("使用方向键调节，Home 和 End 跳到两端；按 Enter 或空格查看所有显示器")
            : UiLanguage::text("使用方向键调节，Home 和 End 跳到两端"));
        if (available) {
            const auto &info = m_displays[m_homeId].info;
            m_home->setAccessibleName(UiLanguage::text("%1亮度").arg(displayName(info)));
            m_home->setToolTip(multiple ? UiLanguage::text("调节此显示器亮度 · 轻点太阳图标查看所有显示器")
                                       : UiLanguage::text("上下拖动或滚轮调节显示器亮度"));
            m_home->setValue(info.percent);
            m_home->setBadgeText(percentText(info.percent));
        }
    }
    if (m_fallback && m_hasModel) m_fallback->setVisible(!available);
    if (m_entry) {
        m_entry->setVisible(multiple);
        m_entry->setText(QString::number(m_order.size()));
        m_entry->setAccessibleName(m_entry->text());
        m_entry->setAccessibleDescription(UiLanguage::text("查看全部 %1 台显示器").arg(m_order.size()));
    }
    if (m_empty) m_empty->setVisible(m_order.isEmpty());
    if (m_summary) {
        m_summary->setVisible(!m_order.isEmpty());
        m_summary->setText(UiLanguage::text("%1 台显示器 · 分别调节亮度").arg(m_order.size()));
    }
    for (const auto &id : std::as_const(m_order)) renderCard(m_displays[id]);
    if (m_cards) {
        bool reorder = false;
        for (int i = 0; i < m_order.size(); ++i)
            if (!m_cards->itemAt(i) || m_cards->itemAt(i)->widget() != m_displays[m_order[i]].card) reorder = true;
        if (reorder) {
            while (auto *item = m_cards->takeAt(0)) delete item;
            for (const auto &id : std::as_const(m_order)) m_cards->addWidget(m_displays[id].card);
        }
        m_cards->invalidate();
    }
}

QWidget *SystemPopover::buildDisplayPage(QWidget *parent)
{
    // Home is constructed first and owns the shared model through this popover.
    Q_ASSERT(m_displayBrightness);
    return m_displayBrightness->buildPage(parent);
}
