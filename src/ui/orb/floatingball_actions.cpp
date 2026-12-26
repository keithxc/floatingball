#include "floatingball.h"
#include "desktopactions.h"
#include "systempopover.h"
#include <QTimer>

const QStringList &FloatingBall::availableActions()
{
    static const QStringList ids{
        QStringLiteral("vdesk1"),
        QStringLiteral("vdesk2"),
        QStringLiteral("vdesk3"),
        QStringLiteral("vdesk4"),
        QStringLiteral("back"),
        QStringLiteral("overview"),
        QStringLiteral("crosshair"),
        QStringLiteral("clipboard"),
        QStringLiteral("deck"),
        QStringLiteral("paste"),
        QStringLiteral("copy"),
        QStringLiteral("record"),
        QStringLiteral("desktop"),
        QStringLiteral("minimize_all"),
        QStringLiteral("ime"),
        QStringLiteral("terminal"),
        QStringLiteral("browser"),
        QStringLiteral("home"),
        QStringLiteral("downloads"),
        QStringLiteral("trash"),
        QStringLiteral("launcher"),
        QStringLiteral("win_hub"),
        QStringLiteral("tray_hub"),
        QStringLiteral("sys_hub"),
        QStringLiteral("tools_hub"),
        QStringLiteral("close_active")
    };
    return ids;
}

QStringList FloatingBall::defaultOrbitActions()
{
#ifdef Q_OS_LINUX
    return {
        QStringLiteral("launcher"),
        QStringLiteral("sys_hub"),
        QStringLiteral("tray_hub"),
        QStringLiteral("overview"),
        QStringLiteral("tools_hub")
    };
#elif defined(Q_OS_MACOS)
    return {
        QStringLiteral("launcher"),
        QStringLiteral("sys_hub"),
        QStringLiteral("overview"),
        QStringLiteral("clipboard"),
        QStringLiteral("tools_hub")
    };
#else
    return {
        QStringLiteral("back"),
        QStringLiteral("overview"),
        QStringLiteral("crosshair"),
        QStringLiteral("clipboard"),
        QStringLiteral("deck")
    };
#endif
}

QString FloatingBall::actionLabel(const QString &id) const
{
    if (id.startsWith(QLatin1String("vdesk")) && id.size() == 6) {
        const int idx = id.at(5).digitValue() - 1;
        static const QString defaults[4]{
            QStringLiteral("桌面 1 · 広"), QStringLiteral("桌面 2 · 栞"),
            QStringLiteral("桌面 3 · 発"), QStringLiteral("桌面 4 · 伝")
        };
        if (idx >= 0 && idx < 4) {
            if (m_statusMonitor && idx < m_statusMonitor->snapshot().virtualDesktops.size()) {
                const auto &vd = m_statusMonitor->snapshot().virtualDesktops[idx];
                return tr("桌面 %1 · %2").arg(idx + 1).arg(vd.name) + (vd.current ? tr("（当前）") : QString());
            }
            return defaults[idx];
        }
    }
    if (id == QLatin1String("back")) return tr("全局返回");
    if (id == QLatin1String("forward")) return tr("全局前进");
    if (id == QLatin1String("overview")) return tr("多任务全览");
    if (id == QLatin1String("desktop")) return tr("显示桌面");
    if (id == QLatin1String("minimize_all")) return tr("全收桌面（隐藏所有窗口）");
#ifdef Q_OS_LINUX
    if (id == QLatin1String("crosshair") || id == QLatin1String("capture")) return tr("截屏 / 录屏");
#else
    if (id == QLatin1String("crosshair") || id == QLatin1String("capture")) return tr("区域截图");
#endif
    if (id == QLatin1String("clipboard")) return tr("触控剪贴板");
    if (id == QLatin1String("deck")) return tr("触控甲板");
    if (id == QLatin1String("paste")) return tr("一键粘贴");
    if (id == QLatin1String("copy")) return tr("一键复制");
    if (id == QLatin1String("record")) return tr("屏幕录制");
    if (id == QLatin1String("ime")) return tr("切换输入法");
    if (id == QLatin1String("terminal")) return tr("打开终端");
    if (id == QLatin1String("browser")) return tr("打开浏览器");
    if (id == QLatin1String("home")) return tr("打开主目录");
    if (id == QLatin1String("downloads")) return tr("下载目录");
    if (id == QLatin1String("trash")) return tr("废纸篓");
    if (id == QLatin1String("launcher")) return tr("开始菜单 · 所有应用");
    if (id == QLatin1String("win_hub")) return tr("当前打开的窗口");
    if (id == QLatin1String("tray_hub")) {
        const int n = m_statusMonitor ? m_statusMonitor->trayItems().size()
            : (m_primaryPeer ? m_primaryPeer->statusMonitor()->trayItems().size() : 0);
        return n > 0 ? tr("托盘与通知 (%1)").arg(n) : tr("托盘与通知");
    }
    if (id == QLatin1String("notifications")) return tr("通知中心");
    if (id == QLatin1String("sys_hub")) return tr("系统控制中心");
    if (id == QLatin1String("tools_hub")) return tr("常用触控工具");
    if (id == QLatin1String("close_active")) return tr("关闭当前窗口");
    return id;
}

void FloatingBall::openNotificationTarget(const NotificationItem &item)
{
    const QPoint anchor = anchorCenterGlobal().toPoint();
    const QString effectiveDe = SystemStatusMonitor::canonicalNotificationDesktopEntry(
        item.desktopEntry, item.appName, item.appIconName);
    auto *mon = statusMonitor();
    if (mon) {
        mon->markNotificationRead(item.seqId);
        mon->markNotificationsReadForApp(effectiveDe, item.appName, effectiveDe);
    }
    refreshAttentionBearings();

    // 1. Prefer activating an open window or installed app matching the notification
    DesktopActions::Outcome out;
    if (dockModel()->activateOrLaunchByHint(item.appName, effectiveDe, &out)) {
        if (!out.message.isEmpty()) DesktopActions::showToast(out.message, anchor);
        return;
    }

    // 2. Otherwise activate a matching minimized-to-tray StatusNotifierItem (e.g. Telegram / Motrix)
    if (mon) {
        for (const TrayItemInfo &ti : mon->trayItems()) {
            if (SystemStatusMonitor::notificationMatchesApp(item, ti.id, ti.title)) {
                mon->activateTrayItem(ti, anchor, this);
                DesktopActions::showToast(tr("✓ 已唤起 %1").arg(ti.title), anchor);
                return;
            }
        }
    }

    // 3. Fallback (e.g. system/daemon alert with no window): open Notification Center directly!
    openSystemPopover(SystemPopover::TabNotifications);
}

void FloatingBall::executeSlotItem(const RadialSlotItem &item)
{
    const QPoint anchor = anchorCenterGlobal().toPoint();
    if (item.kind == RadialSlotItem::AppSlot) {
        dockModel()->clearAttentionForApp(item.app);
        statusMonitor()->markNotificationsReadForApp(item.app.appKey, item.app.name, item.app.id);
        refreshAttentionBearings();
        const auto outcome = dockModel()->toggleOrActivate(item.app);
        if (!outcome.message.isEmpty())
            DesktopActions::showToast(outcome.message, anchor);
        return;
    }
    if (item.kind == RadialSlotItem::NotificationSlot) {
        openNotificationTarget(item.notificationItem);
        return;
    }
    if (item.kind == RadialSlotItem::TraySlot) {
        if (item.id == QLatin1String("tray:empty")) return;
        statusMonitor()->markNotificationsReadForApp(item.trayItem.id, item.trayItem.title);
        refreshAttentionBearings();
        QWidget *surfaceAnchor = (m_fanOverlay && m_fanOverlay->isVisible() &&
                                  m_fanOverlay->overlayMode() == RadialFanOverlay::TapFanMode)
            ? static_cast<QWidget *>(m_fanOverlay)
            : static_cast<QWidget *>(this);
        statusMonitor()->activateTrayItem(item.trayItem, item.centerGlobal.toPoint(), surfaceAnchor);
        DesktopActions::showToast(tr("✓ %1").arg(item.trayItem.title), anchor);
        return;
    }
    if (item.kind == RadialSlotItem::TrayMenuSlot) {
        statusMonitor()->triggerTrayMenuEntry(item.trayItem, item.trayMenuEntry.id);
        DesktopActions::showToast(tr("✓ %1 · %2").arg(item.trayItem.title, item.trayMenuEntry.label), anchor);
        return;
    }
    if (item.kind == RadialSlotItem::SystemSlot) {
        auto *mon = statusMonitor();
        if (item.id == QLatin1String("sys_wifi")) {
            openSystemPopover(SystemPopover::TabWifi);
        } else if (item.id == QLatin1String("sys_bluetooth")) {
            openSystemPopover(SystemPopover::TabBluetooth);
        } else if (item.id == QLatin1String("sys_mihomo")) {
            openSystemPopover(SystemPopover::TabMihomo);
        } else if (item.id == QLatin1String("sys_dnd")) {
            DesktopActions::showToast(mon->toggleDoNotDisturb(), anchor);
        } else if (item.id == QLatin1String("sys_nightlight")) {
            DesktopActions::showToast(mon->toggleNightLight(), anchor);
        } else if (item.id == QLatin1String("sys_power")) {
            DesktopActions::showToast(mon->cyclePowerProfile(), anchor);
        } else if (item.id == QLatin1String("sys_display")) {
            mon->openKdeModule(QStringLiteral("kcm_kscreen"));
        } else if (item.id == QLatin1String("sys_audio")) {
            toggleQuickDeck();
        } else if (item.id == QLatin1String("sys_lock")) {
            mon->lockScreen();
        } else if (item.id == QLatin1String("sys_sleep")) {
            mon->openPowerMenu();
        } else if (item.id == QLatin1String("sys_settings")) {
            mon->openKdeModule(QString());
        }
        return;
    }
    if (!item.id.isEmpty()) executeAction(item.id);
}

void FloatingBall::executeAction(const QString &id)
{
    const QPoint center = anchorCenterGlobal().toPoint();
    auto toastOutcome = [center](const DesktopActions::Outcome &out) {
        if (!out.message.isEmpty()) DesktopActions::showToast(out.message, center);
    };

    if (id.startsWith(QLatin1String("vdesk")) && id.size() == 6) {
        const int idx = id.at(5).digitValue() - 1;
        if (idx >= 0) {
            bool already = false;
            QString label;
            if (statusMonitor()->switchVirtualDesktop(idx, &already, &label)) {
                if (already) {
                    toastOutcome(DesktopActions::showDesktop());
                } else {
                    DesktopActions::showToast(tr("✓ 已切换至桌面 %1").arg(label.isEmpty() ? QString::number(idx + 1) : label), center);
                }
            } else {
                toastOutcome(DesktopActions::showOverview());
            }
        }
        return;
    }

    if (id == QLatin1String("back")) toastOutcome(DesktopActions::navigateBack());
    else if (id == QLatin1String("forward")) toastOutcome(DesktopActions::navigateForward());
    else if (id == QLatin1String("overview")) toastOutcome(DesktopActions::showOverview());
    else if (id == QLatin1String("desktop")) toastOutcome(DesktopActions::showDesktop());
    else if (id == QLatin1String("minimize_all")) toastOutcome(dockModel()->minimizeAllWindows());
    else if (id == QLatin1String("crosshair") || id == QLatin1String("capture")) captureRegion();
    else if (id == QLatin1String("clipboard")) toggleClipboardBubble();
    else if (id == QLatin1String("deck")) toggleQuickDeck();
    else if (id == QLatin1String("notifications")) openSystemPopover(SystemPopover::TabNotifications);
    else if (id == QLatin1String("paste")) toastOutcome(DesktopActions::pasteClipboard());
    else if (id == QLatin1String("copy")) toastOutcome(DesktopActions::copySelection());
    else if (id == QLatin1String("record")) recordScreen();
    else if (id == QLatin1String("ime")) {
        const auto out = DesktopActions::switchInputMethod();
        toastOutcome(out);
        const QString curIm = statusMonitor()->snapshot().inputLabel;
        triggerImeFlash(curIm == QStringLiteral("双") ? QStringLiteral("EN") : QStringLiteral("双"));
    }
    else if (id == QLatin1String("terminal")) toastOutcome(DesktopActions::openTerminal());
    else if (id == QLatin1String("browser")) toastOutcome(DesktopActions::openBrowser());
    else if (id == QLatin1String("home")) toastOutcome(DesktopActions::openHomeFolder());
    else if (id == QLatin1String("downloads")) toastOutcome(DesktopActions::openDownloadsFolder());
    else if (id == QLatin1String("trash")) toastOutcome(DesktopActions::openTrash());
    else if (id == QLatin1String("launcher")) toggleAppLauncher();
    else if (id == QLatin1String("sys_hub")) openSystemPopover(SystemPopover::TabHome);
    else if (id == QLatin1String("close_active")) {
        const QList<DockAppEntry> openWins = dockModel()->openWindows();
        const DockAppEntry *target = nullptr;
        for (const DockAppEntry &w : openWins) {
            if (w.active && !w.minimized) {
                target = &w;
                break;
            }
        }
        if (!target) {
            for (const DockAppEntry &w : openWins) {
                if (w.active) {
                    target = &w;
                    break;
                }
            }
        }
        if (target) {
            toastOutcome(dockModel()->quitApp(*target));
        } else {
            toastOutcome(DesktopActions::closeActiveWindow());
        }
    }
}

void FloatingBall::captureRegion()
{
    closeFan(true);
    const QPoint center = anchorCenterGlobal().toPoint();
    QTimer::singleShot(60, this, [center] {
        const auto out = DesktopActions::triggerNativeScreenshot();
        if (!out.message.isEmpty()) DesktopActions::showToast(out.message, center);
    });
}

void FloatingBall::recordScreen()
{
    closeFan(true);
    const QPoint center = anchorCenterGlobal().toPoint();
    QTimer::singleShot(60, this, [center] {
        const auto out = DesktopActions::triggerNativeScreenRecord();
        if (!out.message.isEmpty()) DesktopActions::showToast(out.message, center);
    });
}
