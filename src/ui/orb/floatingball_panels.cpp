#include "floatingball.h"
#include "applauncher.h"
#include "clipboardbubble.h"
#include "desktopactions.h"
#include "floatingwindow.h"
#include "platform_capabilities.h"
#include "quickdeck.h"
#include "systempopover.h"
#include <QApplication>
#include <QDesktopServices>
#include <QMenu>
#include <QSettings>
#include <QUrl>

ClipboardBubble *FloatingBall::clipboardBubble()
{
    if (m_primaryPeer) return m_primaryPeer->clipboardBubble();
    if (!m_clipboardBubble)
        m_clipboardBubble = new ClipboardBubble(nullptr);
    return m_clipboardBubble;
}

QuickDeck *FloatingBall::quickDeck()
{
    if (m_primaryPeer) return m_primaryPeer->quickDeck();
    if (!m_quickDeck) {
        m_quickDeck = new QuickDeck(nullptr);
        connect(m_quickDeck, &QuickDeck::captureRequested, this, &FloatingBall::captureRegion);
        connect(m_quickDeck, &QuickDeck::recordRequested, this, &FloatingBall::recordScreen);
        connect(m_quickDeck, &QuickDeck::settingsRequested, this, &FloatingBall::showSettings);
        connect(m_quickDeck, &QuickDeck::audioStateChanged, this, &FloatingBall::setSystemAudioState);
        connect(m_quickDeck, &QuickDeck::brightnessStateChanged, this, [this](int pct) {
            if (m_statusMonitor) m_statusMonitor->updateBrightness(pct, true);
        });
    }
    return m_quickDeck;
}

SystemPopover *FloatingBall::systemPopover()
{
    if (m_primaryPeer) return m_primaryPeer->systemPopover();
    if (!m_systemPopover) {
        m_systemPopover = new SystemPopover(statusMonitor(), nullptr);
        connect(m_systemPopover, &SystemPopover::audioStateChanged, this, &FloatingBall::setSystemAudioState);
        connect(m_systemPopover, &SystemPopover::brightnessStateChanged, this, [this](int pct) {
            if (m_statusMonitor) m_statusMonitor->updateBrightness(pct, true);
        });
        connect(m_systemPopover, &SystemPopover::quickDeckRequested, this, &FloatingBall::toggleQuickDeck);
        connect(m_systemPopover, &SystemPopover::orbSettingsRequested, this, &FloatingBall::showSettings);
        connect(m_systemPopover, &SystemPopover::updateSettingsRequested, this, &FloatingBall::showUpdateSettings);
        connect(m_systemPopover, &SystemPopover::notificationActivated, this, &FloatingBall::openNotificationTarget);
    }
    return m_systemPopover;
}

void FloatingBall::openSystemPopover(int tab)
{
    if (m_quickDeck && m_quickDeck->isVisible()) m_quickDeck->hide();
    if (m_clipboardBubble && m_clipboardBubble->isVisible()) m_clipboardBubble->hide();
    if (m_appLauncher && m_appLauncher->isVisible()) m_appLauncher->hide();
    const int clamped = qBound(0, tab, static_cast<int>(SystemPopover::TabNotifications));
    systemPopover()->revealTab(static_cast<SystemPopover::Tab>(clamped), anchorCenterGlobal().toPoint());
}

AppLauncherPopover *FloatingBall::appLauncher()
{
    if (m_primaryPeer) return m_primaryPeer->appLauncher();
    if (!m_appLauncher) {
        m_appLauncher = new AppLauncherPopover(dockModel(), nullptr);
        connect(m_appLauncher, &AppLauncherPopover::dismissed, this, [this] {
            if (FloatingBall *owner = m_launcherOwnerBall.data()) {
                m_launcherOwnerBall = nullptr;
                if (owner->m_hiddenForLauncher) {
                    owner->m_hiddenForLauncher = false;
                    if (!m_userHiddenAll && !owner->m_hiddenOnThisScreen)
                        owner->show();
                }
            }
        });
    }
    return m_appLauncher;
}

void FloatingBall::toggleAppLauncher()
{
    auto *launcher = appLauncher();
    if (launcher->isVisible()) {
        launcher->hide();
        return;
    }
    if (m_quickDeck && m_quickDeck->isVisible()) m_quickDeck->hide();
    if (m_clipboardBubble && m_clipboardBubble->isVisible()) m_clipboardBubble->hide();
    if (m_systemPopover && m_systemPopover->isVisible()) m_systemPopover->hide();

    std::optional<AppLauncherWave::RailEdge> edge;
    switch (m_dockSide) {
    case DockLeft:   edge = AppLauncherWave::RailEdge::Left; break;
    case DockRight:  edge = AppLauncherWave::RailEdge::Right; break;
    case DockTop:    edge = AppLauncherWave::RailEdge::Top; break;
    case DockBottom: edge = AppLauncherWave::RailEdge::Bottom; break;
    default: break;
    }

    const QPoint anchor = anchorCenterGlobal().toPoint();
    FloatingBall *primary = m_primaryPeer ? m_primaryPeer.data() : this;
    if (isVisible()) {
        m_hiddenForLauncher = true;
        primary->m_launcherOwnerBall = this;
        hide();
    }
    launcher->reveal(anchor, false, edge);
}

void FloatingBall::toggleClipboardBubble()
{
    if (m_quickDeck && m_quickDeck->isVisible()) m_quickDeck->hide();
    if (m_systemPopover && m_systemPopover->isVisible()) m_systemPopover->hide();
    if (m_appLauncher && m_appLauncher->isVisible()) m_appLauncher->hide();
    clipboardBubble()->reveal(anchorCenterGlobal().toPoint(), true, ForegroundAction::capture(dockModel()));
}

void FloatingBall::toggleQuickDeck()
{
    if (m_clipboardBubble && m_clipboardBubble->isVisible()) m_clipboardBubble->hide();
    if (m_systemPopover && m_systemPopover->isVisible()) m_systemPopover->hide();
    if (m_appLauncher && m_appLauncher->isVisible()) m_appLauncher->hide();
    quickDeck()->reveal(anchorCenterGlobal().toPoint(), true, ForegroundAction::capture(dockModel()));
}

void FloatingBall::showSlotContextMenu(int slotIndex, const QPoint &globalPos)
{
    if (!m_fanOverlay) return;
    const auto slotsData = m_fanOverlay->slotsData();
    if (slotIndex < 0 || slotIndex >= slotsData.size()) return;
    const RadialSlotItem item = slotsData[slotIndex];

    if (item.kind == RadialSlotItem::TraySlot) {
        if (item.id != QLatin1String("tray:empty")) {
            statusMonitor()->openTrayItemMenu(item.trayItem, globalPos, this);
        }
        return;
    }
    if (item.kind == RadialSlotItem::SystemSlot) {
        auto *mon = statusMonitor();
        closeFan(true);
        if (item.id == QLatin1String("sys_wifi")) {
            mon->openKdeModule(QStringLiteral("kcm_networkmanagement"));
        } else if (item.id == QLatin1String("sys_bluetooth")) {
            mon->openKdeModule(QStringLiteral("kcm_bluetooth"));
        } else if (item.id == QLatin1String("sys_mihomo")) {
            QSettings s;
            QString base = s.value(QStringLiteral("mihomo/url"), QStringLiteral("http://127.0.0.1:9090")).toString().trimmed();
            while (base.endsWith(QLatin1Char('/'))) base.chop(1);
            QDesktopServices::openUrl(QUrl(base + QStringLiteral("/ui/")));
        } else if (item.id == QLatin1String("sys_dnd")) {
            mon->openKdeModule(QStringLiteral("kcm_notifications"));
        } else if (item.id == QLatin1String("sys_power")) {
            mon->openKdeModule(QStringLiteral("kcm_powerdevilprofilesconfig"));
        } else if (item.id == QLatin1String("sys_audio")) {
            mon->openKdeModule(QStringLiteral("kcm_pulseaudio"));
        } else if (item.id == QLatin1String("sys_nightlight")) {
            mon->openKdeModule(QStringLiteral("kcm_nightlight"));
        } else if (item.id == QLatin1String("sys_display")) {
            mon->openKdeModule(QStringLiteral("kcm_kscreen"));
        } else {
            mon->openKdeModule(QString());
        }
        return;
    }
    if (item.id == QLatin1String("launcher")) {
        closeFan(true);
        statusMonitor()->openKRunner();
        return;
    }
    if (item.id == QLatin1String("sys_hub")) {
        closeFan(true);
        statusMonitor()->openKdeModule(QString());
        return;
    }
    if (item.kind == RadialSlotItem::NotificationSlot) {
        m_menuOpen = true;
        QPointer<FloatingBall> owner(this);
        QMenu menu;
        connect(this, &QObject::destroyed, &menu, &QMenu::close);
        menu.addAction(tr("打开 %1").arg(item.notificationItem.displayAppName()), this, [this, item] {
            closeFan(true);
            openNotificationTarget(item.notificationItem);
        });
        menu.addAction(tr("标为已读"), this, [this, item] {
            statusMonitor()->markNotificationsReadForApp(
                item.notificationItem.desktopEntry,
                item.notificationItem.appName,
                item.notificationItem.desktopEntry);
            statusMonitor()->markNotificationRead(item.notificationItem.seqId);
            if (m_fanOverlay) m_fanOverlay->refreshLiveLayout();
            refreshAttentionBearings();
        });
        menu.addSeparator();
        menu.addAction(tr("打开通知中心"), this, [this] {
            closeFan(true);
            openSystemPopover(SystemPopover::TabNotifications);
        });
        FloatingWindow::execPopupMenu(&menu, globalPos);
        if (!owner) return;
        m_menuOpen = false;
        refreshBallOpacity();
        return;
    }
    if (item.kind != RadialSlotItem::AppSlot) {
        showContextMenu(globalPos);
        return;
    }

    m_menuOpen = true;
    QPointer<FloatingBall> owner(this);
    QMenu menu;
    connect(this, &QObject::destroyed, &menu, &QMenu::close);
    menu.addAction(tr("切换 / 打开 %1").arg(item.app.name), this, [this, item] {
        closeFan(true);
        executeSlotItem(item);
    });
    if (!item.app.launchTarget.isEmpty()) {
        const bool pinned = dockModel()->isPinned(item.app.launchTarget);
        menu.addAction(pinned ? tr("从悬浮 Dock 取消固定") : tr("固定到悬浮 Dock"), this, [this, item] {
            const bool nowPinned = dockModel()->togglePin(item.app.launchTarget);
            DesktopActions::showToast(
                nowPinned ? tr("★ 已固定 %1 到悬浮 Dock").arg(item.app.name)
                          : tr("已取消固定 %1").arg(item.app.name),
                anchorCenterGlobal().toPoint());
        });
    }
    if (item.app.running) {
        menu.addSeparator();
        menu.addAction(tr("退出 %1").arg(item.app.name), this, [this, item] {
            const auto out = dockModel()->quitApp(item.app);
            DesktopActions::showToast(out.message, anchorCenterGlobal().toPoint());
        });
    }
    FloatingWindow::execPopupMenu(&menu, globalPos);
    if (!owner) return;
    m_menuOpen = false;
    refreshBallOpacity();
}

void FloatingBall::showContextMenu(const QPoint &globalPos)
{
    m_menuOpen = true;
    refreshBallOpacity();
    QPointer<FloatingBall> owner(this);
    QMenu menu;
    connect(this, &QObject::destroyed, &menu, &QMenu::close);
    if (PlatformCapabilities::unifiedCaptureMenu()) {
        menu.addAction(tr("截屏 / 录屏"), this, &FloatingBall::captureRegion);
    } else {
        menu.addAction(tr("区域截图"), this, &FloatingBall::captureRegion);
        menu.addAction(tr("屏幕录制"), this, &FloatingBall::recordScreen);
    }
    menu.addAction(tr("触控剪贴板"), this, &FloatingBall::toggleClipboardBubble);
    menu.addAction(tr("触控快捷甲板"), this, &FloatingBall::toggleQuickDeck);
    menu.addAction(tr("通知中心"), this, [this] { openSystemPopover(SystemPopover::TabNotifications); });
    menu.addSeparator();

    if (m_dockSide != DockFree) {
        if (m_edgeTucked) {
            menu.addAction(tr("恢复正圆主球"), this, [this] {
                m_manualTucked = false;
                expandFromEdge();
            });
        } else {
            menu.addAction(tr("靠边收成竖胶囊"), this, [this] {
                tuckToEdgeCapsule(true, true);
            });
        }
    }
    if (!m_attentionAnglesRad.isEmpty() || (m_statusMonitor && m_statusMonitor->snapshot().hasNotificationDot())) {
        menu.addAction(tr("清除未读消息方位红点"), this, &FloatingBall::clearNotificationDot);
    }
    menu.addSeparator();
    if (QGuiApplication::screens().size() > 1) {
        if (m_multiScreenEnabled) {
            menu.addAction(tr("在此屏幕隐藏悬浮球"), this, [this] { setHiddenOnThisScreen(true); });
            menu.addAction(tr("恢复全部屏幕悬浮球"), this, &FloatingBall::restoreAllScreenBalls);
        } else {
            menu.addAction(tr("在全部屏幕显示悬浮球"), this, &FloatingBall::restoreAllScreenBalls);
        }
    }
    menu.addAction(tr("悬浮球设置…"), this, &FloatingBall::showSettings);
    menu.addSeparator();
    menu.addAction(tr("退出悬浮球"), qApp, &QApplication::quit);
    FloatingWindow::execPopupMenu(&menu, globalPos);
    if (!owner) return;
    m_menuOpen = false;
    refreshBallOpacity();
}
