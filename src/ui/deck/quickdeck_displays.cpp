#include "quickdeck.h"
#include "adaptive_ui.h"
#include "desktopactions.h"
#include "relative_slider_horizontal.h"
#include "uilanguage.h"
#include "uiicons.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QPointer>
#include <QPropertyAnimation>
#include <QScreen>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionComboBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <utility>

namespace {
constexpr int FullDisplayText = Qt::UserRole + 1;

// Hardware names may be arbitrarily long. The closed selector elides data;
// the popup wraps the complete identity and capability, including long tokens.
class DisplayDelegate final : public QStyledItemDelegate {
public:
    explicit DisplayDelegate(QListView *view) : QStyledItemDelegate(view), m_view(view) {}
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const int width = qMax(1, m_view->viewport()->width() - 20);
        const auto bounds = QFontMetrics(option.font).boundingRect(
            QRect(0, 0, width, QWIDGETSIZE_MAX), Qt::TextWrapAnywhere,
            index.data(FullDisplayText).toString());
        return QSize(width + 20, bounds.height() + 16);
    }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem background(option);
        initStyleOption(&background, index);
        background.text.clear();
        m_view->style()->drawControl(QStyle::CE_ItemViewItem, &background, p, m_view);
        p->save();
        p->setFont(option.font);
        p->setPen(option.palette.color(option.state & QStyle::State_Selected
            ? QPalette::HighlightedText : QPalette::Text));
        p->drawText(option.rect.adjusted(10, 8, -10, -8),
                    Qt::TextWrapAnywhere | Qt::AlignVCenter | Qt::AlignLeading,
                    index.data(FullDisplayText).toString());
        p->restore();
    }
private:
    QListView *m_view;
};

class DisplaySelector final : public QComboBox {
public:
    explicit DisplaySelector(QWidget *parent) : QComboBox(parent)
    {
        auto *list = new QListView(this);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setResizeMode(QListView::Adjust);
        setView(list);
        setItemDelegate(new DisplayDelegate(list));
        setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        setMinimumWidth(1);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setStyleSheet(QStringLiteral(
            "QComboBox { padding:5px 9px; color:#e7eef8; background:rgba(213,232,255,15);"
            " border:1px solid rgba(211,229,255,48); border-radius:9px; }"
            "QComboBox:hover { background:rgba(213,232,255,26); }"
            "QComboBox:focus { border-color:#7cc8ff; }"
            "QComboBox::drop-down { width:24px; border:none; background:transparent; }"
            "QComboBox::down-arrow { width:0; height:0; }"
            "QListView { background:#202936; color:#e7eef8; border:1px solid #536277;"
            " selection-background-color:#365b7b; selection-color:white; }"));
    }
    void refreshText()
    {
        const QSignalBlocker blocker(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const int width = qMax(0, style()->subControlRect(QStyle::CC_ComboBox, &option,
            QStyle::SC_ComboBoxEditField, this).width() - 6);
        for (int i = 0; i < count(); ++i)
            setItemText(i, AdaptiveUi::elidedDataText(QFontMetricsF(font(), this),
                                                   itemData(i, FullDisplayText).toString().simplified(), width));
        setMinimumHeight(AdaptiveUi::minControlHeight(font(), 20));
    }
protected:
    void paintEvent(QPaintEvent *event) override
    {
        QComboBox::paintEvent(event);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const QPointF center = style()->subControlRect(QStyle::CC_ComboBox, &option,
                                                       QStyle::SC_ComboBoxArrow, this).center();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#d0ddec"), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(QPolygonF{center + QPointF(-3.5, -1.5), center + QPointF(0, 2),
                                      center + QPointF(3.5, -1.5)});
    }
    bool event(QEvent *event) override
    {
        const bool result = QComboBox::event(event);
        if (event->type() == QEvent::Resize || event->type() == QEvent::FontChange
            || event->type() == QEvent::ApplicationFontChange || event->type() == QEvent::StyleChange)
            refreshText();
        return result;
    }
    void showPopup() override
    {
        view()->setMinimumWidth(width());
        view()->setMaximumWidth(width());
        QComboBox::showPopup();
    }
};

QString displayCaption(const DisplayBrightnessInfo &display)
{
    QString text = display.name;
    if (display.isPrimary) text += QStringLiteral(" · ") + UiLanguage::text("主显示器");
    return text + QStringLiteral(" · ") + (display.controllable
        ? UiLanguage::text("可调节亮度") : UiLanguage::text("不支持亮度调节"));
}

// Match display_brightness's legacy representative, independently of selection.
int representativeDisplay(const QList<DisplayBrightnessInfo> &displays)
{
    int first = -1;
    for (int i = 0; i < displays.size(); ++i) {
        if (!displays[i].controllable) continue;
        if (displays[i].isPrimary) return i;
        if (first < 0) first = i;
    }
    return first;
}
} // namespace

void QuickDeck::setupBrightness(QWidget *card, QVBoxLayout *layout)
{
    m_displayControls = new QWidget(card);
    auto *controls = new QVBoxLayout(m_displayControls);
    controls->setContentsMargins(0, 0, 0, 0);
    controls->setSpacing(6);
    m_displaySelector = new DisplaySelector(m_displayControls);
    m_displaySelector->setObjectName(QStringLiteral("deckDisplaySelector"));
    m_displaySelector->setAccessibleName(UiLanguage::text("选择亮度显示器"));
    m_displaySelector->setAccessibleDescription(UiLanguage::text("选择要调节的显示器，不支持亮度调节的显示器也会列出"));
    controls->addWidget(m_displaySelector);
    m_displayStatus = new QLabel(m_displayControls);
    m_displayStatus->setObjectName(QStringLiteral("deckDisplayStatus"));
    m_displayStatus->setTextFormat(Qt::PlainText);
    AdaptiveUi::configureWrapLabel(m_displayStatus);
    controls->addWidget(m_displayStatus);
    m_displayControls->hide();
    layout->addWidget(m_displayControls);
    connect(m_displaySelector, &QComboBox::currentIndexChanged, this, &QuickDeck::selectBrightnessDisplay);

    m_brightnessRow = new QWidget(card);
    m_brightnessRow->setObjectName(QStringLiteral("deckBrightnessRow"));
    auto *brightLayout = new QHBoxLayout(m_brightnessRow);
    brightLayout->setContentsMargins(0, 0, 0, 0);
    brightLayout->setSpacing(8);
    auto *brightIcon = new QToolButton(m_brightnessRow);
    brightIcon->setEnabled(false);
    brightIcon->setIcon(FloatingIcons::make(FloatingIcons::Sun, QColor("#fde68a"), 19));
    brightIcon->setToolButtonStyle(Qt::ToolButtonIconOnly);
    brightIcon->setAccessibleName(UiLanguage::text("亮度"));
    AdaptiveUi::fitButton(brightIcon);
    brightIcon->setMinimumSize(42, qMax(42, AdaptiveUi::minControlHeight(font())));
    brightLayout->addWidget(brightIcon);
    m_brightnessSlider = new RelativeHorizontalSlider(m_brightnessRow);
    m_brightnessSlider->setObjectName(QStringLiteral("deckBrightnessSlider"));
    m_brightnessSlider->setAccessibleName(UiLanguage::text("亮度"));
    m_brightnessSlider->setAccessibleDescription(UiLanguage::text("左右拖动调节亮度，使用方向键微调"));
    m_brightnessSlider->setRange(0, 100);
    m_brightnessSlider->setValue(70);
    m_brightnessSlider->setMinimumHeight(36);
    m_brightnessSlider->setMinimumWidth(32);
    m_brightnessSlider->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    brightLayout->addWidget(m_brightnessSlider, 1);
    m_brightnessValue = new QLabel(QStringLiteral("70%"), m_brightnessRow);
    m_brightnessValue->setMinimumWidth(m_brightnessValue->fontMetrics().horizontalAdvance(QStringLiteral("100%")) + 8);
    m_brightnessValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    brightLayout->addWidget(m_brightnessValue);
    m_brightnessRow->hide();
    layout->addWidget(m_brightnessRow);

    // Keep the legacy test-probed timer and revision contract for acceptBrightness.
    m_brightnessDebounce = new QTimer(this);
    m_brightnessDebounce->setSingleShot(true);
    m_brightnessDebounce->setInterval(75);
    connect(m_brightnessSlider, &QSlider::valueChanged, this, [this](int val) {
        const int index = m_displaySelector->currentIndex();
        if (m_hasDisplaySnapshot && (index < 0 || index >= m_displays.size()
                                     || !m_displays[index].controllable)) return;
        m_pendingBrightness = val;
        m_brightnessValue->setText(QStringLiteral("%1%").arg(val));
        if (m_hasDisplaySnapshot) {
            const auto display = m_displays[index];
            queueDisplayBrightness(display.id, val);
            if (index == representativeDisplay(m_displays)) emit brightnessStateChanged(val);
        } else {
            ++m_brightnessRevision;
            m_brightnessDebounce->start();
            emit brightnessStateChanged(val);
        }
        // Nothing may dereference this after either emission.
    });
    connect(m_brightnessDebounce, &QTimer::timeout, this, [this] {
        DesktopActions::setBrightness(m_pendingBrightness);
    });
}

void QuickDeck::queueDisplayBrightness(const QString &id, int percent)
{
    m_displayRevisions[id] = ++m_brightnessRevision;
    m_displayEdits[id] = percent;
    auto *timer = m_displayDebounces.value(id);
    if (!timer) {
        timer = new QTimer(this);
        timer->setSingleShot(true);
        timer->setInterval(75);
        m_displayDebounces.insert(id, timer);
        connect(timer, &QTimer::timeout, this, [this, id] {
            for (const auto &display : m_displays) {
                if (display.id == id && display.controllable && m_displayEdits.contains(id)) {
                    const int percent = m_displayEdits.value(id);
                    // Fence reads issued during the debounce as well as before
                    // the edit. Only a read issued after submission may correct it.
                    m_displayRevisions[id] = ++m_brightnessRevision;
                    DesktopActions::setDisplayBrightness(id, percent);
                    return;
                }
            }
        });
    }
    timer->start();
}

void QuickDeck::syncBrightness()
{
    const auto platform = QGuiApplication::platformName();
    if ((platform == QStringLiteral("offscreen") || platform == QStringLiteral("minimal"))
        && !DesktopActions::hasDisplayBrightnessBackendForTesting()) return;
    if (m_brightnessDebounce->isActive()) return;
    QPointer<QuickDeck> self(this);
    const auto query = ++m_displayQuery;
    const auto revision = ++m_brightnessRevision;
    DesktopActions::queryDisplaysBrightness([self, query, revision](QList<DisplayBrightnessInfo> displays) {
        if (self) self->acceptDisplaysBrightness(query, revision, std::move(displays));
    });
}

void QuickDeck::acceptDisplaysBrightness(quint64 query, quint64 revision, QList<DisplayBrightnessInfo> displays)
{
    if (query != m_displayQuery || (!m_hasDisplaySnapshot && revision != m_brightnessRevision)) return;
    QHash<QString, int> counts;
    for (const auto &display : displays) ++counts[display.id];
    QSet<QString> controllableIds;
    int selected = -1;
    for (int i = 0; i < displays.size(); ++i) {
        auto &display = displays[i];
        display.controllable &= !display.id.isEmpty() && counts.value(display.id) == 1;
        display.percent = qBound(0, display.percent, 100);
        if (display.name.isEmpty()) display.name = UiLanguage::text("显示器 %1").arg(i + 1);
        if (display.controllable) controllableIds.insert(display.id);
        if (!m_selectedDisplayId.isEmpty() && display.id == m_selectedDisplayId) selected = i;
        // Keep optimism only for pending writes or reads older than this ID's
        // latest edit/submission. Hardware rounding and external changes win
        // on the next fresh read, regardless of equality with the requested value.
        auto *timer = m_displayDebounces.value(display.id);
        if (timer && !timer->isActive() && revision >= m_displayRevisions.value(display.id))
            m_displayEdits.remove(display.id);
    }
    // Losing an ID or its capability cancels its entire local write history.
    // A later reconnection must start from the backend's current value.
    for (auto it = m_displayDebounces.begin(); it != m_displayDebounces.end();) {
        if (controllableIds.contains(it.key())) { ++it; continue; }
        it.value()->stop();
        it.value()->deleteLater();
        m_displayEdits.remove(it.key());
        m_displayRevisions.remove(it.key());
        it = m_displayDebounces.erase(it);
    }
    const int preferred = representativeDisplay(displays);
    const bool anyControllable = preferred >= 0;
    m_hasDisplaySnapshot = true;
    m_displays = std::move(displays);
    if (selected < 0) selected = preferred >= 0 ? preferred : (m_displays.isEmpty() ? -1 : 0);
    {
        const QSignalBlocker blocker(m_displaySelector);
        m_displaySelector->clear();
        for (const auto &display : m_displays) {
            const QString text = displayCaption(display);
            m_displaySelector->addItem(text, display.id);
            const int i = m_displaySelector->count() - 1;
            m_displaySelector->setItemData(i, text, FullDisplayText);
            m_displaySelector->setItemData(i, text, Qt::ToolTipRole);
            m_displaySelector->setItemData(i, text, Qt::AccessibleTextRole);
            m_displaySelector->setItemData(i, text, Qt::AccessibleDescriptionRole);
        }
        m_displaySelector->setCurrentIndex(selected);
        static_cast<DisplaySelector *>(m_displaySelector)->refreshText();
    }
    m_displaySelector->setVisible(m_displays.size() >= 2);
    m_displayControls->setVisible(m_displays.size() >= 2
        || (selected >= 0 && !m_displays[selected].controllable));
    m_brightnessRow->setVisible(anyControllable);
    QPointer<QuickDeck> self(this);
    if (selected >= 0) selectBrightnessDisplay(selected);
    else fitBrightnessContent();
    if (!self) return;
    // Last operation: receivers can delete us, including in synchronous queries.
    if (preferred >= 0) {
        const auto display = m_displays[preferred];
        const int percent = m_displayEdits.value(display.id, display.percent);
        emit brightnessStateChanged(percent);
    }
}

void QuickDeck::selectBrightnessDisplay(int index)
{
    if (index < 0 || index >= m_displays.size()) return;
    const auto &display = m_displays[index];
    // A hotplug refresh can replace the selected display while the mouse is
    // down. Cancel that gesture before the slider is bound to the new device.
    if (m_brightnessSlider->isSliderDown() && m_selectedDisplayId != display.id)
        m_brightnessSlider->setEnabled(false);
    m_selectedDisplayId = display.id;
    m_brightnessSlider->setProperty("displayId", display.id);
    const int percent = m_brightnessSlider->isSliderDown() && display.controllable
        ? m_brightnessSlider->value() : m_displayEdits.value(display.id, display.percent);
    m_pendingBrightness = percent;
    {
        const QSignalBlocker blocker(m_brightnessSlider);
        m_brightnessSlider->setValue(percent);
    }
    m_brightnessSlider->setEnabled(display.controllable);
    m_brightnessSlider->setAccessibleName(UiLanguage::text("%1亮度").arg(display.name));
    const QString status = display.controllable ? UiLanguage::text("左右拖动调节当前显示器亮度")
                                                : UiLanguage::text("此显示器不支持亮度调节");
    m_brightnessSlider->setToolTip(displayCaption(display) + QLatin1Char('\n') + status);
    m_brightnessSlider->setAccessibleDescription(status);
    m_brightnessValue->setText(display.controllable ? QStringLiteral("%1%").arg(percent) : QStringLiteral("--"));
    m_displayStatus->setText(display.controllable ? QString() : status);
    m_displayStatus->setVisible(!display.controllable);
    m_displaySelector->setToolTip(displayCaption(display));
    m_displaySelector->setAccessibleDescription(UiLanguage::text("当前显示器：%1").arg(displayCaption(display)));
    fitBrightnessContent();
}

void QuickDeck::acceptBrightness(quint64 revision, int percent, bool supported)
{
    if (revision != m_brightnessRevision || m_brightnessDebounce->isActive()) return;
    m_brightnessRow->setVisible(supported);
    if (!supported) return;
    percent = qBound(1, percent, 100);
    {
        const QSignalBlocker blocker(m_brightnessSlider);
        m_brightnessSlider->setValue(percent);
    }
    m_brightnessValue->setText(QStringLiteral("%1%").arg(percent));
    QPointer<QuickDeck> self(this);
    fitBrightnessContent();
    if (self) emit self->brightnessStateChanged(percent); // Last operation: receiver may delete us.
}

void QuickDeck::fitBrightnessContent()
{
    if (!isVisible()) return;
    QScreen *screen = QGuiApplication::screenAt(m_anchor);
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return;
    fitToScreen(screen);
    // A reveal animation must not restore the old pre-resize position.
    for (auto *animation : findChildren<QPropertyAnimation *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (animation->propertyName() == "pos") animation->stop();
    }
    const QRect bounds = screen->availableGeometry().adjusted(6, 6, -6, -6);
    move(qBound(bounds.left(), x(), qMax(bounds.left(), bounds.right() - width() + 1)),
         qBound(bounds.top(), y(), qMax(bounds.top(), bounds.bottom() - height() + 1)));
}
