#include "floatingball.h"
#include "radialfan_layout_p.h"
#include <QLineF>
#include <QtMath>

QString RadialFanLayout::shortLabel(QString text, int maxLen)
{
    text = text.trimmed();
    const int dash = text.indexOf(QStringLiteral(" — "));
    if (dash > 0) text = text.mid(dash + 3).trimmed();
    if (text.size() > maxLen) text = text.left(maxLen - 1) + QStringLiteral("…");
    return text;
}

void RadialFanOverlay::recomputeDrilledLayout(const QRect &bounds, qreal scale)
{
    const DrillFrame &top = m_drillStack.last();
    QList<RadialSlotItem> children;

    if (top.key == QLatin1String("windows")) {
        const QList<DockAppEntry> apps = m_owner->dockModel()->dockApps(11, false, true);
        for (const DockAppEntry &app : apps) {
            if (!app.running) continue;
            RadialSlotItem item;
            item.kind = RadialSlotItem::AppSlot;
            item.id = QStringLiteral("app:") + (!app.windowId.isEmpty() ? app.windowId : app.id);
            item.label = app.name;
            item.shortLabel = RadialFanLayout::shortLabel(app.name, 8);
            item.app = app;
            item.isBranchItem = true;
            item.accentColor = app.active ? QColor("#7cc8ff") : QColor("#38bdf8");
            children.append(item);
        }
        // Dedicated true-minimize-all orb right in the Level-2 Windows ring!
        {
            RadialSlotItem hideAll;
            hideAll.kind = RadialSlotItem::ActionSlot;
            hideAll.id = QStringLiteral("minimize_all");
            hideAll.label = QStringLiteral("隐藏全部窗口（真正显示桌面）");
            hideAll.shortLabel = QStringLiteral("全收桌面");
            hideAll.isBranchItem = true;
            hideAll.accentColor = QColor("#34d399");
            children.append(hideAll);
        }
        if (children.isEmpty()) {
            for (const DockAppEntry &app : apps) {
                if (children.size() >= 8) break;
                RadialSlotItem item;
                item.kind = RadialSlotItem::AppSlot;
                item.id = QStringLiteral("app:") + (!app.launchTarget.isEmpty() ? app.launchTarget : app.id);
                item.label = app.name;
                item.shortLabel = RadialFanLayout::shortLabel(app.name, 8);
                item.app = app;
                item.isBranchItem = true;
                item.accentColor = QColor("#38bdf8");
                children.append(item);
            }
        }
    } else if (top.key == QLatin1String("tray")) {
        auto *mon = m_owner->statusMonitor();
        const QList<NotificationItem> unreadAll = mon->unreadNotifications();
        const int totalUnread = qMax(unreadAll.size(), mon->snapshot().unreadNotifications);

        // Always expose Notification Center at the head of the Tray/Notifications ring
        {
            RadialSlotItem notifHub;
            notifHub.kind = RadialSlotItem::ActionSlot;
            notifHub.id = QStringLiteral("notifications");
            notifHub.unreadCount = totalUnread;
            notifHub.label = totalUnread > 0
                ? QStringLiteral("通知中心 · %1 条未读").arg(totalUnread)
                : QStringLiteral("通知中心");
            notifHub.shortLabel = QStringLiteral("通知");
            notifHub.isBranchItem = true;
            notifHub.toggleActive = (totalUnread > 0);
            notifHub.accentColor = totalUnread > 0 ? QColor("#ff5272") : QColor("#9aa8ff");
            children.append(notifHub);
        }

        const auto &trayItems = mon->trayItems();
        for (const TrayItemInfo &ti : trayItems) {
            if (children.size() >= 11) break;
            RadialSlotItem item;
            item.kind = RadialSlotItem::TraySlot;
            item.id = QStringLiteral("tray:") + ti.service + ti.objectPath;
            item.label = ti.title;
            item.shortLabel = RadialFanLayout::shortLabel(ti.title, 7);
            item.trayItem = ti;
            item.isBranchItem = true;
            const QList<NotificationItem> tiUnread = mon->unreadNotificationsForApp(ti.id, ti.title);
            item.unreadCount = tiUnread.size();
            if (!tiUnread.isEmpty()) item.notificationPreview = tiUnread.first().previewText();
            item.toggleActive = (ti.status == QLatin1String("NeedsAttention")) || (item.unreadCount > 0);
            item.accentColor = item.toggleActive ? QColor("#ff5272") : QColor("#66d9ff");
            children.append(item);
        }
        if (trayItems.isEmpty() && totalUnread == 0) {
            RadialSlotItem emptyItem;
            emptyItem.kind = RadialSlotItem::TraySlot;
            emptyItem.id = QStringLiteral("tray:empty");
            emptyItem.label = QStringLiteral("当前无托盘图标");
            emptyItem.shortLabel = QStringLiteral("无托盘");
            emptyItem.isBranchItem = true;
            emptyItem.accentColor = QColor("#66d9ff");
            children.append(emptyItem);
        }
    } else if (top.key == QLatin1String("tray_menu")) {
        for (const TrayMenuEntry &me : top.trayMenuItems) {
            if (children.size() >= 10) break;
            RadialSlotItem item;
            item.kind = RadialSlotItem::TrayMenuSlot;
            item.id = QStringLiteral("traymenu:%1").arg(me.id);
            item.label = me.label;
            item.shortLabel = RadialFanLayout::shortLabel(me.label, 8);
            item.trayItem = top.traySource;
            item.trayMenuEntry = me;
            item.isBranchItem = true;
            item.toggleActive = me.checked;
            item.accentColor = me.checked ? QColor("#38bdf8") : QColor("#66d9ff");
            children.append(item);
        }
    } else if (top.key == QLatin1String("control")) {
        const SystemStatusSnapshot &st = m_owner->statusMonitor()->snapshot();
        auto addSys = [&](const QString &id, const QString &label, const QString &shortLbl, bool active, const QColor &accent) {
            RadialSlotItem item;
            item.kind = RadialSlotItem::SystemSlot;
            item.id = id;
            item.label = label;
            item.shortLabel = shortLbl;
            item.isBranchItem = true;
            item.toggleActive = active;
            item.accentColor = accent;
            children.append(item);
        };
        const QString wifiLabel = st.networkConnected
            ? (st.networkText.isEmpty() ? QStringLiteral("Wi-Fi · 已连接") : QStringLiteral("Wi-Fi · ") + st.networkText)
            : QStringLiteral("Wi-Fi · 未连接");
        addSys(QStringLiteral("sys_wifi"), wifiLabel, st.networkConnected ? QStringLiteral("Wi-Fi") : QStringLiteral("无网"),
               st.networkConnected, QColor("#38bdf8"));
        addSys(QStringLiteral("sys_bluetooth"),
               st.bluetoothPowered ? QStringLiteral("蓝牙 · 设备与电量") : QStringLiteral("蓝牙 · 已关闭"),
               st.bluetoothPowered ? QStringLiteral("蓝牙") : QStringLiteral("蓝牙关"),
               st.bluetoothPowered, QColor("#3b82f6"));
        addSys(QStringLiteral("sys_mihomo"),
               QStringLiteral("Mihomo · 代理模式与节点"),
               QStringLiteral("Mihomo"),
               true, QColor("#34d399"));
        addSys(QStringLiteral("sys_dnd"),
               st.dndEnabled ? QStringLiteral("勿扰模式 · 已开启") : QStringLiteral("勿扰模式 · 已关闭"),
               st.dndEnabled ? QStringLiteral("勿扰开") : QStringLiteral("勿扰"),
               st.dndEnabled, QColor("#a855f7"));

        QString pwrShort = QStringLiteral("平衡");
        QColor pwrColor("#38bdf8");
        if (st.powerProfile == QLatin1String("power-saver")) { pwrShort = QStringLiteral("节能"); pwrColor = QColor("#34d399"); }
        else if (st.powerProfile == QLatin1String("performance")) { pwrShort = QStringLiteral("性能"); pwrColor = QColor("#fb7185"); }
        addSys(QStringLiteral("sys_power"), QStringLiteral("电源模式 · ") + pwrShort, pwrShort,
               st.powerProfile == QLatin1String("performance") || st.powerProfile == QLatin1String("power-saver"), pwrColor);
        addSys(QStringLiteral("sys_nightlight"),
               st.nightLightEnabled ? QStringLiteral("夜间护眼 · 已开启") : QStringLiteral("夜间护眼 · 已关闭"),
               st.nightLightEnabled ? QStringLiteral("护眼开") : QStringLiteral("护眼"),
               st.nightLightEnabled, QColor("#f59e0b"));
        addSys(QStringLiteral("sys_audio"), QStringLiteral("声音与亮度滑条"), QStringLiteral("音/亮"), !st.volumeMuted, QColor("#5eead4"));
        addSys(QStringLiteral("sys_display"), QStringLiteral("显示器与多屏"), QStringLiteral("多屏"), false, QColor("#60a5fa"));
        addSys(QStringLiteral("sys_lock"), QStringLiteral("立即锁屏"), QStringLiteral("锁屏"), false, QColor("#cbd5e1"));
        addSys(QStringLiteral("sys_sleep"), QStringLiteral("休眠 / 关机菜单"), QStringLiteral("关机"), false, QColor("#fb7185"));
#ifdef Q_OS_MACOS
        addSys(QStringLiteral("sys_settings"), QStringLiteral("系统设置"), QStringLiteral("设置"), false, QColor("#9aa8ff"));
#else
        addSys(QStringLiteral("sys_settings"), QStringLiteral("KDE 系统设置"), QStringLiteral("设置"), false, QColor("#9aa8ff"));
#endif
    } else if (top.key == QLatin1String("tools")) {
        struct ToolDef { const char *id; const char *shortLbl; const char *color; };
        static const ToolDef kTools[]{
#ifdef Q_OS_LINUX
            {"crosshair",    "截屏/录屏", "#7cc8ff"},
#else
            {"crosshair",    "截图",     "#7cc8ff"},
            {"record",       "录屏",     "#fb7185"},
#endif
            {"clipboard",    "剪贴板",   "#e2e8f0"},
            {"minimize_all", "全收桌面", "#34d399"},
            {"deck",         "触控甲板", "#60a5fa"},
            {"downloads",    "下载",     "#86e0b8"},
            {"trash",        "废纸篓",   "#ff9dad"},
            {"back",         "返回",     "#cbd5e1"},
            {"overview",     "全览",     "#a5b4fc"}
        };
        for (const ToolDef &td : kTools) {
            RadialSlotItem item;
            item.kind = RadialSlotItem::ActionSlot;
            item.id = QString::fromLatin1(td.id);
            item.label = m_owner->actionLabel(item.id);
            item.shortLabel = QString::fromUtf8(td.shortLbl);
            item.isBranchItem = true;
            item.accentColor = QColor(QString::fromLatin1(td.color));
            children.append(item);
        }
    }

    const qreal itemDiam = qBound(40.0, (children.size() >= 9 ? 44.0 : 46.0) * scale, 48.0);
    const qreal itemHalf = itemDiam * 0.5;
    const qreal centerDiam = qBound(42.0, 46.0 * scale, 48.0);
    const qreal backDiam = qBound(38.0, 42.0 * scale, 44.0);

    // 1. Add ← Backtrack breadcrumb orb
    {
        RadialSlotItem back;
        back.kind = RadialSlotItem::BackSlot;
        back.ringIndex = 0;
        back.id = QStringLiteral("__back__");
        back.label = QStringLiteral("划回上一层");
        back.shortLabel = QStringLiteral("返回");
        back.accentColor = QColor("#fbbf24");
        back.centerGlobal = top.backGlobal;
        back.rectGlobal = QRectF(top.backGlobal.x() - backDiam * 0.5, top.backGlobal.y() - backDiam * 0.5, backDiam, backDiam);
        m_slots.append(back);
    }
    // 2. Add Center title orb
    {
        RadialSlotItem center;
        center.kind = RadialSlotItem::CenterSlot;
        center.ringIndex = 0;
        center.id = QStringLiteral("__center__");
        center.label = top.title + QStringLiteral(" · 点此或划向 ← 返回");
        center.shortLabel = top.title;
        center.accentColor = top.accentColor;
        center.centerGlobal = top.centerGlobal;
        center.rectGlobal = QRectF(top.centerGlobal.x() - centerDiam * 0.5, top.centerGlobal.y() - centerDiam * 0.5, centerDiam, centerDiam);
        m_slots.append(center);
    }

    // 3. Place ALL children in ONE clean single ring around top.centerGlobal,
    // leaving a clear ~70-deg open backtrack corridor directly facing ← !
    const int n = children.size();
    const double backDeg = qRadiansToDegrees(qAtan2(top.backGlobal.y() - top.centerGlobal.y(),
                                                    top.backGlobal.x() - top.centerGlobal.x()));
    const double oppDeg = backDeg + 180.0;
    const double usableSpan = (n <= 4) ? 210.0 : (n <= 6 ? 255.0 : 292.0);
    const double stepDeg = (n > 1) ? (usableSpan / (n - 1)) : 0.0;
    const qreal minR = centerDiam * 0.5 + itemHalf + 22.0 * scale;
    const qreal chordR = (n > 1)
        ? ((itemDiam + 10.0 * scale) / (2.0 * qSin(qDegreesToRadians(qMax(10.0, stepDeg * 0.5)))))
        : minR;
    const qreal maxFitR = qMin(
        qMin(top.centerGlobal.x() - bounds.left(), bounds.right() - top.centerGlobal.x()),
        qMin(top.centerGlobal.y() - bounds.top(), bounds.bottom() - top.centerGlobal.y())) - itemHalf - 16.0;
    const qreal ringR = qMax(minR * 0.85, qMin(qMax(minR, chordR), qMax(minR, maxFitR)));

    const double startDeg = oppDeg - usableSpan * 0.5;
    qreal maxFromBall = 0.0;
    for (int i = 0; i < n; ++i) {
        const double deg = (n == 1) ? oppDeg : (startDeg + stepDeg * i);
        const double rad = qDegreesToRadians(deg);
        const QPointF pt = top.centerGlobal + QPointF(qCos(rad), qSin(rad)) * ringR;
        RadialSlotItem item = children[i];
        item.ringIndex = 1;
        item.finalCenterGlobal = pt;
        item.centerGlobal = pt;
        item.rectGlobal = QRectF(pt.x() - itemHalf, pt.y() - itemHalf, itemDiam, itemDiam);
        m_slots.append(item);
        maxFromBall = qMax(maxFromBall, QLineF(m_ballCenterGlobal, pt).length() + itemHalf);
    }
    m_ringRadii.append(ringR);
    m_outermostRadius = qMax(ringR + itemHalf, maxFromBall);
    m_activeRingCount = 1;
}
