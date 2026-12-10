#include "systempopover.h"
#include "systempopover_ui.h"
#include "desktopactions.h"
#include "statusorbrenderer.h"
#include "systemstatus.h"
#include "systemtelemetry.h"
#include <QHBoxLayout>
#include <QToolButton>

using namespace SystemPopoverUi;

void SystemPopover::initializePowerPill(QWidget *parent)
{
    // Clickable Battery + Power Profile Pill (cycles power-saver / balanced / performance)
    m_powerPill = new QToolButton(parent);
    m_powerPill->setObjectName(QStringLiteral("powerPill"));
    m_powerPill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_powerPill->setFixedHeight(28);
    m_powerPill->setText(QStringLiteral("平衡"));
    m_powerPill->setToolTip(QStringLiteral("点击切换功耗模式（节能 / 平衡 / 性能）"));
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

void SystemPopover::initializeHeaderPowerButtons(QWidget *parent, QHBoxLayout *hdrRow)
{
    m_hdrLockBtn = makeHeaderButton(parent, QStringLiteral("hdrIconBtn"), FloatingIcons::Lock, QColor("#e2e8f0"), QStringLiteral("锁屏"));
    connect(m_hdrLockBtn, &QToolButton::clicked, this, [this] { hide(); if (m_monitor) m_monitor->lockScreen(); });
    hdrRow->addWidget(m_hdrLockBtn);
    m_hdrPowerBtn = makeHeaderButton(parent, QStringLiteral("hdrDangerBtn"), FloatingIcons::Power, QColor("#fda4af"), QStringLiteral("关机 / 休眠"));
    connect(m_hdrPowerBtn, &QToolButton::clicked, this, [this] { hide(); if (m_monitor) m_monitor->openPowerMenu(); });
    hdrRow->addWidget(m_hdrPowerBtn);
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
