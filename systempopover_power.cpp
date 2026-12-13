#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "desktopactions.h"
#include "statusorbrenderer.h"
#include "systemstatus.h"
#include "systemtelemetry.h"
#include <QLayout>
#include <QStyle>
#include <QToolButton>

using namespace SystemPopoverUi;

namespace {
// Responsive 4-column -> 2x2 -> 1-column equal-cell dock layout for bottom system actions.
class DockGridLayout final : public QLayout
{
public:
    explicit DockGridLayout(QWidget *parent = nullptr) : QLayout(parent)
    {
        setContentsMargins(0, 0, 0, 0);
        setSpacing(8);
    }
    ~DockGridLayout() override { while (auto *item = takeAt(0)) delete item; }
    void addItem(QLayoutItem *item) override { m_items.append(item); invalidate(); }
    int count() const override { return int(m_items.size()); }
    QLayoutItem *itemAt(int i) const override { return m_items.value(i); }
    QLayoutItem *takeAt(int i) override
    {
        if (i < 0 || i >= count()) return nullptr;
        auto *item = m_items.takeAt(i);
        invalidate();
        return item;
    }
    QSize minimumSize() const override
    {
        int h = 0;
        for (auto *item : m_items) h = qMax(h, item->minimumSize().height());
        return QSize(0, h);
    }
    QSize sizeHint() const override
    {
        int maxW = 0, maxH = 0;
        for (auto *item : m_items) {
            const QSize s = item->sizeHint().expandedTo(item->minimumSize());
            maxW = qMax(maxW, s.width());
            maxH = qMax(maxH, s.height());
        }
        const int n = count();
        const int totalW = n * maxW + qMax(0, n - 1) * spacing();
        return QSize(totalW, maxH);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return arrange(QRect(0, 0, qMax(0, width), 0), false); }
    void setGeometry(const QRect &rect) override { QLayout::setGeometry(rect); arrange(rect, true); }

private:
    int arrange(const QRect &rect, bool apply) const
    {
        const int n = count();
        if (n == 0) return 0;
        const int width = qMax(0, rect.width());
        const int gap = qMax(0, spacing());
        int maxW = 1;
        for (auto *item : m_items)
            maxW = qMax(maxW, item->sizeHint().expandedTo(item->minimumSize()).width());

        int cols = 1;
        if (n >= 4 && width >= 4 * maxW + 3 * gap) cols = 4;
        else if (n >= 2 && width >= 2 * maxW + gap) cols = 2;

        const Qt::LayoutDirection dir = parentWidget() ? parentWidget()->layoutDirection() : Qt::LeftToRight;
        int y = 0;
        for (int rowStart = 0; rowStart < n; rowStart += cols) {
            const int rowCount = qMin(cols, n - rowStart);
            int rowH = 0;
            for (int i = 0; i < rowCount; ++i) {
                auto *item = m_items[rowStart + i];
                const QSize s = item->sizeHint().expandedTo(item->minimumSize());
                rowH = qMax(rowH, s.height());
            }
            if (apply) {
                const int usableW = qMax(0, width - (cols - 1) * gap);
                const int baseCellW = usableW / cols;
                const int extra = usableW - baseCellW * cols;
                int x = 0;
                const QRect rowRect(rect.x(), rect.y() + y, width, rowH);
                for (int i = 0; i < rowCount; ++i) {
                    const int cellW = baseCellW + (i < extra ? 1 : 0);
                    const QRect logical(rect.x() + x, rect.y() + y, cellW, rowH);
                    m_items[rowStart + i]->setGeometry(QStyle::visualRect(dir, rowRect, logical));
                    x += cellW + gap;
                }
            }
            y += rowH + gap;
        }
        return qMax(0, y - gap);
    }

    QList<QLayoutItem *> m_items;
};
} // namespace

void SystemPopover::initializePowerPill(QWidget *parent)
{
    // Clickable Battery + Power Profile Pill (cycles power-saver / balanced / performance)
    m_powerPill = new QToolButton(parent);
    m_powerPill->setObjectName(QStringLiteral("powerPill"));
    m_powerPill->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_powerPill->setText(UiLanguage::text("平衡"));
    applyFontScale(m_powerPill, 0.94, QFont::DemiBold);
    m_powerPill->setMinimumHeight(qMax(32, AdaptiveUi::minControlHeight(m_powerPill->font(), 8)));
    AdaptiveUi::fitButton(m_powerPill);
    m_powerPill->setToolTip(UiLanguage::text("点击切换功耗模式（节能 / 平衡 / 性能）"));
    m_powerPill->setCursor(Qt::PointingHandCursor);
    connect(m_powerPill, &QToolButton::clicked, this, [this] {
        if (!m_monitor) return;
        if (StatusOrbRenderer::formatHeaderPill(m_monitor->snapshot()).opensMonitor) {
            hide();
            DesktopActions::showToast(SystemTelemetry::openSystemMonitor(), mapToGlobal(rect().center()));
            return;
        }
        showStatusBanner(m_monitor->cyclePowerProfile());
        syncHomeFromSnapshot();
    });
}

QWidget *SystemPopover::buildHomeActionDock(QWidget *parent)
{
    auto *dock = new QWidget(parent);
    dock->setObjectName(QStringLiteral("homeActionDock"));
    auto *grid = new DockGridLayout(dock);

    m_hdrOrbSettingsBtn = makeDockButton(
        dock, QStringLiteral("hdrOrbSettingsBtn"), FloatingIcons::Orb, QColor("#7dd3fc"),
        UiLanguage::text("悬浮球"), UiLanguage::text("悬浮球设置"));
    connect(m_hdrOrbSettingsBtn, &QToolButton::clicked, this, [this] {
        hide();
        emit orbSettingsRequested();
    });
    grid->addWidget(m_hdrOrbSettingsBtn);

    m_hdrSettingsBtn = makeDockButton(
        dock, QStringLiteral("dockBtn"), FloatingIcons::Settings, QColor("#e2e8f0"),
        UiLanguage::text("设置"), UiLanguage::text("系统设置"));
    connect(m_hdrSettingsBtn, &QToolButton::clicked, this, [this] {
        hide();
        if (m_monitor) m_monitor->openKdeModule(QString());
    });
    grid->addWidget(m_hdrSettingsBtn);

    m_hdrLockBtn = makeDockButton(
        dock, QStringLiteral("dockBtn"), FloatingIcons::Lock, QColor("#e2e8f0"),
        UiLanguage::text("锁屏"), UiLanguage::text("锁屏"));
    connect(m_hdrLockBtn, &QToolButton::clicked, this, [this] {
        hide();
        if (m_monitor) m_monitor->lockScreen();
    });
    grid->addWidget(m_hdrLockBtn);

    m_hdrPowerBtn = makeDockButton(
        dock, QStringLiteral("dockDangerBtn"), FloatingIcons::Power, QColor("#fda4af"),
        UiLanguage::text("电源"), UiLanguage::text("关机 / 休眠"));
    connect(m_hdrPowerBtn, &QToolButton::clicked, this, [this] {
        hide();
        if (m_monitor) m_monitor->openPowerMenu();
    });
    grid->addWidget(m_hdrPowerBtn);

    return dock;
}

void SystemPopover::syncPowerPill(const SystemStatusSnapshot &st)
{
    // Header integrated Battery + Power Profile (laptop) or CPU + RAM telemetry pill (desktop)
    if (m_powerPill) {
        const auto pill = StatusOrbRenderer::formatHeaderPill(st);
        m_powerPill->setText(pill.text);
        m_powerPill->setToolTip(pill.tooltip);
        m_powerPill->setProperty("accent", pill.accent);
        repolish(m_powerPill);
    }
}
