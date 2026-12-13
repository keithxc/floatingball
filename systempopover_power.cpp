#include "systempopover.h"
#include "uilanguage.h"
#include "systempopover_ui.h"
#include "desktopactions.h"
#include "statusorbrenderer.h"
#include "systemstatus.h"
#include "systemtelemetry.h"
#include <QToolButton>

using namespace SystemPopoverUi;

void SystemPopover::initializePowerPill(QWidget *parent)
{
    // Clickable Battery + Power Profile Pill (cycles power-saver / balanced / performance)
    auto *pill = new SmoothPillButton(parent);
    pill->setAccentAware(true);
    m_powerPill = pill;
    m_powerPill->setObjectName(QStringLiteral("powerPill"));
    m_powerPill->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_powerPill->setText(UiLanguage::text("平衡"));
    applyFontScale(m_powerPill, 0.88, QFont::DemiBold);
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

void SystemPopover::initializeHeaderPowerButtons(QWidget *parent, AdaptiveUi::AdaptiveOverflowBar *bar)
{
    m_hdrLockBtn = makeHeaderButton(parent, QStringLiteral("hdrIconBtn"), FloatingIcons::Lock,
                                    QColor("#e2e8f0"), UiLanguage::text("锁屏"));
    connect(m_hdrLockBtn, &QToolButton::clicked, this, [this] {
        hide();
        if (m_monitor) m_monitor->lockScreen();
    });
    bar->addButton(m_hdrLockBtn, 24);

    m_hdrPowerBtn = makeHeaderButton(parent, QStringLiteral("hdrDangerBtn"), FloatingIcons::Power,
                                     QColor("#fda4af"), UiLanguage::text("关机 / 休眠"));
    connect(m_hdrPowerBtn, &QToolButton::clicked, this, [this] {
        hide();
        if (m_monitor) m_monitor->openPowerMenu();
    });
    bar->addButton(m_hdrPowerBtn, 28);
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
