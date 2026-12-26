#include "floatingball.h"
#include "fb_spec_gen.h"
#include "radialfan_layout_p.h"
#include "motionpreferences.h"
#ifdef Q_OS_WIN
#include "windowsnative.h"
#endif
#include <QGuiApplication>
#include <QLineF>
#include <QSet>
#include <QtMath>
#include <algorithm>
#include <cmath>

void RadialFanOverlay::recomputeFanLayout()
{
    m_slots.clear();
    m_ringRadii.clear();
    m_activeRingCount = 1;
    if (!m_owner) return;

    m_ballCenterGlobal = m_owner->anchorCenterGlobal();
    QScreen *screen = m_owner->placementScreen();
    if (!screen) return;
    setProperty("floatingballAssignedScreen", QVariant::fromValue(screen));

    const QRect screenGeo = screen->geometry();
    const QRect bounds = screen->availableGeometry();
    if (geometry() != screenGeo) {
        setGeometry(screenGeo);
    }

    const qreal scale = m_owner->screenScale();

    // ========================================================================
    // DRILLED SINGLE-RING LEVEL (Kando-style fluid drill-down + ← backtrack!)
    // ========================================================================
    if (!m_drillStack.isEmpty()) {
        recomputeDrilledLayout(bounds, scale);
        return;
    }

    // ========================================================================
    // UNIFIED PC DESKTOP + TOUCH MULTI-RING LAYOUT:
    //   • Ring 0 (Innermost): Fixed system action buttons (muscle memory!)
    //   • Ring 1..K (Outer): ALL currently open windows, clustered by app,
    //     automatically expanding across concentric arcs to fit 0..100+ windows!
    // ========================================================================
    bool tabletTouch = false;
#ifdef Q_OS_WIN
    const auto posture = WindowsNative::queryTabletPosture();
    tabletTouch = posture.slateMode || posture.lastPointer != WindowsNative::PointerKind::Mouse;
#endif
    const qreal baseSlotDp = tabletTouch ? FbSpec::TabletTouch::kFanSlotDiameterDp
                                         : FbSpec::DesktopPointer::kFanSlotDiameterDp;
    const qreal baseRadiusDp = tabletTouch ? FbSpec::TabletTouch::kFanInnerRadiusDp
                                           : FbSpec::DesktopPointer::kFanInnerRadiusDp;
    const double baseSweepDeg = tabletTouch ? FbSpec::TabletTouch::kFanSweepDeg
                                            : FbSpec::DesktopPointer::kFanSweepDeg;

    m_slotDiameter = qBound(40.0, baseSlotDp * scale, tabletTouch ? 56.0 : 50.0);
    const qreal ballRadius = qMax(m_owner->width(), m_owner->height()) / 2.0;
    m_fanRadius = qMax(ballRadius + m_slotDiameter * 0.5 + 15.0 * scale, baseRadiusDp * scale);

    const qreal reach = m_fanRadius + m_slotDiameter * 0.5 + 8.0;
    const bool nearLeft = (m_ballCenterGlobal.x() - reach) < bounds.left();
    const bool nearRight = (m_ballCenterGlobal.x() + reach) > bounds.right();
    const bool nearTop = (m_ballCenterGlobal.y() - reach) < bounds.top();
    const bool nearBottom = (m_ballCenterGlobal.y() + reach) > bounds.bottom();

    const bool onLeftHalf = nearLeft ? true : (nearRight ? false : (m_ballCenterGlobal.x() <= bounds.center().x()));
    double centerDeg = onLeftHalf ? 0.0 : 180.0;
    double sweepDeg = baseSweepDeg;
    bool cornerQuadrant = false;

    if ((nearLeft || nearRight) && (nearTop || nearBottom)) {
        cornerQuadrant = true;
        sweepDeg = 94.0;
        if (nearLeft && nearTop) centerDeg = 45.0;
        else if (nearRight && nearTop) centerDeg = 135.0;
        else if (nearRight && nearBottom) centerDeg = -135.0;
        else centerDeg = -45.0;
    } else if (nearTop && !nearLeft && !nearRight) {
        centerDeg = 90.0;
        sweepDeg = 152.0;
    } else if (nearBottom && !nearLeft && !nearRight) {
        centerDeg = -90.0;
        sweepDeg = 152.0;
    }

    // ------------------------------------------------------------------------
    // Ring 0 (Innermost Fixed Ring): 5 core system buttons
    // ------------------------------------------------------------------------
    const QStringList innerActions = m_owner->orbitActions();
    const int count0 = innerActions.size();
    const double step0 = count0 > 1 ? sweepDeg / (count0 - 1) : 36.0;
    const double minDisjointRadius =
        (m_slotDiameter + 6.5 * scale) / (2.0 * qSin(qDegreesToRadians(qMax(12.0, step0 * 0.5))));
    const double maxScreenRadius = qMax(m_fanRadius, qMin(bounds.width(), bounds.height()) * 0.44);
    m_fanRadius = qMin(maxScreenRadius, qMax(m_fanRadius, minDisjointRadius));

    const bool rightSide = qCos(qDegreesToRadians(centerDeg)) < -0.01;
    bool reverseSweep = false;
    if (cornerQuadrant) {
        if (nearRight && nearTop) reverseSweep = true;
        else if (nearLeft && nearBottom) reverseSweep = false;
        else if (nearLeft && nearTop) reverseSweep = (m_owner->dockSide() == FloatingBall::DockTop);
        else reverseSweep = (m_owner->dockSide() != FloatingBall::DockBottom);
    } else if (nearTop && !nearLeft && !nearRight) {
        reverseSweep = true;
    } else if (nearBottom && !nearLeft && !nearRight) {
        reverseSweep = false;
    } else {
        reverseSweep = rightSide;
    }
    const double startDeg0 = reverseSweep ? (centerDeg + sweepDeg * 0.5) : (centerDeg - sweepDeg * 0.5);
    const double dir0 = reverseSweep ? -1.0 : 1.0;

    QRectF group0;
    QList<QPointF> rawCenters0;
    for (int i = 0; i < count0; ++i) {
        const double deg = startDeg0 + dir0 * step0 * i;
        const double rad = qDegreesToRadians(deg);
        const QPointF pt = m_ballCenterGlobal + QPointF(qCos(rad), qSin(rad)) * m_fanRadius;
        rawCenters0.append(pt);
        const QRectF r(pt.x() - m_slotDiameter * 0.5, pt.y() - m_slotDiameter * 0.5,
                       m_slotDiameter, m_slotDiameter);
        group0 = (i == 0) ? r : group0.united(r);
    }

    QPointF clampShift0(0, 0);
    if (group0.left() < bounds.left() + 2) clampShift0.setX(bounds.left() + 2 - group0.left());
    else if (group0.right() > bounds.right() - 2) clampShift0.setX(bounds.right() - 2 - group0.right());
    if (group0.top() < bounds.top() + 2) clampShift0.setY(bounds.top() + 2 - group0.top());
    else if (group0.bottom() > bounds.bottom() - 2) clampShift0.setY(bounds.bottom() - 2 - group0.bottom());

    const qreal prog = (m_mode == FlickFanMode || MotionPreferences::reduced())
        ? 1.0 : qBound(0.0, m_progress, 1.0);
    const qreal d0Anim = (m_mode == FlickFanMode) ? m_slotDiameter : (m_slotDiameter * (0.35 + 0.65 * prog));
    QList<QPointF> finalCentersPlaced;
    QList<qreal> finalDiametersPlaced;

    auto populateFixedActionMeta = [](RadialSlotItem *item) {
        const QString &id = item->id;
        if (id == QLatin1String("launcher")) {
            item->shortLabel = QStringLiteral("开始");
            item->accentColor = QColor("#7cc8ff");
        } else if (id == QLatin1String("sys_hub")) {
            item->shortLabel = QStringLiteral("控制");
            item->accentColor = QColor("#9aa8ff");
        } else if (id == QLatin1String("tray_hub")) {
            item->shortLabel = QStringLiteral("托盘 ›");
            item->drillKey = QStringLiteral("tray");
            item->isBranchHub = true;
            item->accentColor = QColor("#66d9ff");
        } else if (id == QLatin1String("tools_hub")) {
            item->shortLabel = QStringLiteral("工具 ›");
            item->drillKey = QStringLiteral("tools");
            item->isBranchHub = true;
            item->accentColor = QColor("#86e0b8");
        } else if (id == QLatin1String("win_hub")) {
            item->shortLabel = QStringLiteral("窗口 ›");
            item->drillKey = QStringLiteral("windows");
            item->isBranchHub = true;
            item->accentColor = QColor("#38bdf8");
        } else if (id == QLatin1String("overview")) {
            item->shortLabel = QStringLiteral("全览");
            item->accentColor = QColor("#a5b4fc");
        } else if (id == QLatin1String("minimize_all") || id == QLatin1String("desktop")) {
            item->shortLabel = QStringLiteral("桌面");
            item->accentColor = QColor("#34d399");
        } else if (id == QLatin1String("crosshair") || id == QLatin1String("capture")) {
            item->shortLabel = QStringLiteral("截屏");
            item->accentColor = QColor("#7cc8ff");
        } else if (id == QLatin1String("clipboard")) {
            item->shortLabel = QStringLiteral("剪贴");
            item->accentColor = QColor("#e2e8f0");
        } else if (id == QLatin1String("deck")) {
            item->shortLabel = QStringLiteral("甲板");
            item->accentColor = QColor("#60a5fa");
        } else if (id == QLatin1String("ime")) {
            item->shortLabel = QStringLiteral("输入法");
            item->accentColor = QColor("#7dd3fc");
        } else if (id == QLatin1String("close_active")) {
            item->shortLabel = QStringLiteral("关闭");
            item->accentColor = QColor("#ff5f57");
        }
    };

    for (int i = 0; i < count0; ++i) {
        RadialSlotItem item;
        item.kind = RadialSlotItem::ActionSlot;
        item.ringIndex = 0;
        item.id = innerActions[i];
        item.label = m_owner->actionLabel(item.id);
        populateFixedActionMeta(&item);
        const QPointF finalCenter = rawCenters0[i] + clampShift0;
        item.finalCenterGlobal = finalCenter;
        item.centerGlobal = (m_mode == FlickFanMode)
            ? finalCenter
            : (m_ballCenterGlobal + (finalCenter - m_ballCenterGlobal) * prog);
        item.rectGlobal = QRectF(item.centerGlobal.x() - d0Anim * 0.5,
                                 item.centerGlobal.y() - d0Anim * 0.5,
                                 d0Anim, d0Anim);
        m_slots.append(item);
        finalCentersPlaced.append(finalCenter);
        finalDiametersPlaced.append(m_slotDiameter);
    }

    m_ringRadii.append(m_fanRadius);
    m_outermostRadius = m_fanRadius + m_slotDiameter * 0.5;
    m_activeRingCount = 1;

    if (!m_owner->dockModeEnabled()) return;

    // ------------------------------------------------------------------------
    // Ring 1..K: Auto-Expanding All Currently Open Windows (0..100+ windows!)
    // + Unmatched Unread App Notifications (e.g. minimized-to-tray apps / system alerts)
    // so tapping the ball ALWAYS reveals which exact app triggered any red dot!
    // ------------------------------------------------------------------------
    const QList<DockAppEntry> openWins = m_owner->dockModel()->openWindows();
    auto *mon = m_owner->statusMonitor();
    const QList<NotificationItem> unreadNotifs = mon ? mon->unreadNotifications() : QList<NotificationItem>{};
    if (openWins.isEmpty() && unreadNotifs.isEmpty()) return;

    auto extractWindowMicroTag = [](const DockAppEntry &app) -> QString {
        QString cap = app.caption.trimmed();
        if (!cap.isEmpty()) {
            for (const QString &sep : {QStringLiteral(" — "), QStringLiteral(" - "), QStringLiteral(" – "), QStringLiteral(" | ")}) {
                const int pos = cap.lastIndexOf(sep);
                if (pos > 0) {
                    const QString tail = cap.mid(pos + sep.size()).trimmed();
                    const QString head = cap.left(pos).trimmed();
                    // Strip trailing app-name suffix (e.g. "nvim ball.cpp — Kitty" -> "nvim ball.cpp")
                    if (!app.name.isEmpty() && tail.contains(app.name, Qt::CaseInsensitive)) {
                        cap = head;
                    } else if (head.size() <= 16) {
                        cap = head;
                    }
                    break;
                }
            }
            // Extract concise distinguishing token (filename / host / site)
            cap.remove(QStringLiteral("https://")).remove(QStringLiteral("http://"));
            if (cap.contains(QLatin1Char('/'))) {
                const QString base = cap.section(QLatin1Char('/'), -1).trimmed();
                if (!base.isEmpty()) cap = base;
            }
            if (cap.size() > 5) cap = cap.left(4) + QStringLiteral("…");
            if (!cap.isEmpty()) return cap;
        }
        QString nm = app.name.trimmed();
        if (nm.size() > 5) nm = nm.left(4) + QStringLiteral("…");
        return nm;
    };

    QList<RadialSlotItem> windowQueue;
    windowQueue.reserve(openWins.size() + unreadNotifs.size());
    QSet<quint64> matchedNotifSeqIds;
    for (const DockAppEntry &win : openWins) {
        RadialSlotItem item;
        item.kind = RadialSlotItem::AppSlot;
        item.id = QStringLiteral("app:") + (!win.windowId.isEmpty() ? win.windowId
                                           : (!win.launchTarget.isEmpty() ? win.launchTarget : win.id));
        if (!win.caption.isEmpty() && win.caption.compare(win.name, Qt::CaseInsensitive) != 0) {
            item.label = win.name + QStringLiteral(" — ") + win.caption;
        } else {
            item.label = win.name;
        }
        item.shortLabel = extractWindowMicroTag(win);
        item.app = win;
        if (mon) {
            const QList<NotificationItem> appUnread =
                mon->unreadNotificationsForApp(win.appKey, win.name, win.id);
            if (!appUnread.isEmpty()) {
                item.unreadCount = appUnread.size();
                item.notificationPreview = appUnread.first().previewText();
                item.notificationItem = appUnread.first();
                item.app.demandsAttention = true;
                for (const NotificationItem &n : appUnread) matchedNotifSeqIds.insert(n.seqId);
            }
        }
        item.toggleActive = item.app.demandsAttention;
        windowQueue.append(item);
    }

    // Surface background/minimized-to-tray/system unread notifications as dedicated
    // glowing NotificationSlot orbs grouped by app (appended after open windows so
    // existing open window angles stay 100% spatially stable!).
    QStringList notifGroupOrder;
    QHash<QString, QList<NotificationItem>> notifGroups;
    for (const NotificationItem &n : unreadNotifs) {
        if (matchedNotifSeqIds.contains(n.seqId)) continue;
        QString key = !n.desktopEntry.trimmed().isEmpty()
            ? n.desktopEntry.trimmed().toLower()
            : n.displayAppName().toLower();
        if (key.endsWith(QLatin1String(".desktop"))) key.chop(8);
        if (!notifGroups.contains(key)) notifGroupOrder.append(key);
        notifGroups[key].append(n);
    }
    for (const QString &gKey : notifGroupOrder) {
        const QList<NotificationItem> &grp = notifGroups[gKey];
        if (grp.isEmpty()) continue;
        const NotificationItem &latest = grp.first();
        RadialSlotItem item;
        item.kind = RadialSlotItem::NotificationSlot;
        item.id = QStringLiteral("notif:") + QString::number(latest.seqId);
        item.label = latest.displayAppName();
        item.shortLabel = RadialFanLayout::shortLabel(latest.displayAppName(), 6);
        item.notificationItem = latest;
        item.unreadCount = grp.size();
        item.notificationPreview = latest.previewText();
        item.toggleActive = true;
        item.accentColor = QColor("#ff4d6d");
        windowQueue.append(item);
    }
    if (windowQueue.isEmpty()) return;

    const bool includeCloseActive = !openWins.isEmpty();
    const int totalWins = windowQueue.size();
    const int totalOuterSlots = totalWins + (includeCloseActive ? 1 : 0);
    const double halfScanSweep = cornerQuadrant ? 47.0 : 87.0;
    const double preferredCloseTailMag = cornerQuadrant ? 47.0 : 80.0;

    auto scanArcSegments = [&](qreal radius, const QRectF &safeBounds) -> QList<QPair<double, double>> {
        QList<QPair<double, double>> runs;
        double curStart = 0.0;
        bool inRun = false;
        const int steps = qRound(halfScanSweep * 2.0);
        for (int s = 0; s <= steps; ++s) {
            const double offset = -halfScanSweep + s;
            const double rad = qDegreesToRadians(centerDeg + offset);
            const QPointF pt = m_ballCenterGlobal + QPointF(qCos(rad), qSin(rad)) * radius;
            const bool ok = safeBounds.contains(pt);
            if (ok && !inRun) {
                curStart = offset;
                inRun = true;
            } else if (!ok && inRun) {
                if ((offset - 1.0) - curStart >= 4.0)
                    runs.append({curStart, offset - 1.0});
                inRun = false;
            }
        }
        if (inRun && (halfScanSweep - curStart) >= 4.0) {
            runs.append({curStart, halfScanSweep});
        }
        return runs;
    };

    // Adaptive diameter solver: keeps spacious 48-50pt orbs for everyday window counts,
    // and smoothly tightens down only when 40..100+ windows are open so every window fits on-screen!
    qreal outerDiameter = (totalOuterSlots <= 8 ? 50.0
        : (totalOuterSlots <= 20 ? 46.0
           : (totalOuterSlots <= 40 ? 42.0
              : (totalOuterSlots <= 65 ? 37.0 : 33.0)))) * scale;
    outerDiameter = qBound(22.0, outerDiameter, 52.0);

    while (outerDiameter > 22.5) {
        const qreal halfD = outerDiameter * 0.5;
        const qreal stepR = outerDiameter * 0.95 + qMax(4.2, 6.0 * scale);
        const qreal firstGap = (m_slotDiameter + outerDiameter) * 0.5 + qMax(14.0, 18.0 * scale);
        const QRectF safe = QRectF(bounds).adjusted(halfD + 5.0, halfD + 5.0, -halfD - 5.0, -halfD - 5.0);
        int estCap = 0;
        for (int r = 1; r <= 36 && estCap < totalOuterSlots; ++r) {
            const qreal radius = m_fanRadius + firstGap + (r - 1) * stepR;
            auto segs = scanArcSegments(radius, safe);
            if (segs.isEmpty()) {
                if (radius > qMax(bounds.width(), bounds.height())) break;
                continue;
            }
            if (reverseSweep) {
                std::reverse(segs.begin(), segs.end());
            }
            const double chordRatio = qMin(0.95, (outerDiameter + 4.5 * scale) / (2.0 * radius));
            const double minStep = qMax(3.6, qRadiansToDegrees(2.0 * qAsin(chordRatio)));
            for (int si = 0; si < segs.size(); ++si) {
                const auto &seg = segs[si];
                if (r == 1 && includeCloseActive && si == segs.size() - 1) {
                    const double closeOff = reverseSweep
                        ? qBound(seg.first, -preferredCloseTailMag, seg.second)
                        : qBound(seg.first, preferredCloseTailMag, seg.second);
                    estCap += 1; // fixed close_active orb at Ring 1 tail
                    const double appSpan = reverseSweep
                        ? (seg.second - (closeOff + minStep))
                        : ((closeOff - minStep) - seg.first);
                    if (appSpan >= 0.0) {
                        estCap += qMax(1, static_cast<int>(qFloor(appSpan / minStep)) + 1);
                    }
                } else {
                    estCap += qMax(1, static_cast<int>(qFloor((seg.second - seg.first) / minStep)) + 1);
                }
            }
        }
        if (estCap >= totalOuterSlots) break;
        outerDiameter = qMax(22.0, outerDiameter - 2.5);
    }

    const qreal halfItem = outerDiameter * 0.5;
    const qreal ringStep = outerDiameter * 0.95 + qMax(4.2, 6.0 * scale);
    const qreal firstRingGap = (m_slotDiameter + outerDiameter) * 0.5 + qMax(14.0, 18.0 * scale);
    const QRectF safeBounds = QRectF(bounds).adjusted(halfItem + 5.0, halfItem + 5.0,
                                                      -halfItem - 5.0, -halfItem - 5.0);

    auto fitsWithoutOverlap = [&](const QPointF &candidate, qreal candDiam) {
        if (QLineF(candidate, m_ballCenterGlobal).length() < ballRadius + candDiam * 0.5 + 4.0)
            return false;
        for (int k = 0; k < finalCentersPlaced.size(); ++k) {
            const qreal minDist = (candDiam + finalDiametersPlaced[k]) * 0.5 + 3.0;
            if (QLineF(candidate, finalCentersPlaced[k]).length() < minDist)
                return false;
        }
        return true;
    };

    int winCursor = 0;
    bool closePlaced = !includeCloseActive;
    for (int r = 1; r <= 42 && (winCursor < totalWins || !closePlaced); ++r) {
        const qreal radius = m_fanRadius + firstRingGap + (r - 1) * ringStep;
        auto segs = scanArcSegments(radius, safeBounds);
        if (segs.isEmpty()) {
            if (radius > std::hypot(bounds.width(), bounds.height())) break;
            continue;
        }
        if (reverseSweep) {
            std::reverse(segs.begin(), segs.end());
        }

        const double chordRatio = qMin(0.95, (outerDiameter + 4.5 * scale) / (2.0 * radius));
        const double minAngleStep = qMax(3.5, qRadiansToDegrees(2.0 * qAsin(chordRatio)));
        const qreal ringDelay = qMin(0.32, r * 0.035);
        const qreal ringProg = qBound(0.0, (m_progress - ringDelay) / qMax(0.25, 1.0 - ringDelay), 1.0);
        const qreal effProg = (m_mode == FlickFanMode || MotionPreferences::reduced()) ? 1.0 : ringProg;

        // Pin "Close Active Window" at the fixed tail anchor of Ring 1 (last segment's tail),
        // so muscle memory stays rock-solid across 1..100+ open windows and apps overflow to Ring 2+.
        double reservedCloseOffset = 0.0;
        QPointF reservedCloseCenter;
        bool hasReservedClose = false;
        if (!closePlaced) {
            const auto &lastSeg = segs.last();
            const double targetOff = reverseSweep
                ? qBound(lastSeg.first, -preferredCloseTailMag, lastSeg.second)
                : qBound(lastSeg.first, preferredCloseTailMag, lastSeg.second);
            const double stepIn = reverseSweep ? 1.0 : -1.0;
            const int maxTries = qMax(1, static_cast<int>(qCeil(lastSeg.second - lastSeg.first)) + 1);
            for (int t = 0; t < maxTries; ++t) {
                const double candOff = targetOff + stepIn * t;
                if (candOff < lastSeg.first - 0.01 || candOff > lastSeg.second + 0.01) break;
                const double rad = qDegreesToRadians(centerDeg + candOff);
                const QPointF pt = m_ballCenterGlobal + QPointF(qCos(rad), qSin(rad)) * radius;
                if (safeBounds.contains(pt) && fitsWithoutOverlap(pt, outerDiameter)) {
                    reservedCloseOffset = candOff;
                    reservedCloseCenter = pt;
                    hasReservedClose = true;
                    break;
                }
            }
        }

        int placedInRing = 0;
        for (int si = 0; si < segs.size(); ++si) {
            if (winCursor >= totalWins) break;
            QPair<double, double> seg = segs[si];
            const bool isCloseSeg = (hasReservedClose && si == segs.size() - 1);
            if (isCloseSeg) {
                if (reverseSweep) {
                    seg.first = reservedCloseOffset + minAngleStep;
                } else {
                    seg.second = reservedCloseOffset - minAngleStep;
                }
                if (seg.second < seg.first - 0.01) {
                    continue;
                }
            }

            const double arcSpanDeg = qMax(0.0, seg.second - seg.first);
            const int segMaxCap = qMax(1, static_cast<int>(qFloor(arcSpanDeg / minAngleStep)) + 1);
            const int remaining = totalWins - winCursor;
            int count = qMin(segMaxCap, remaining);

            // Stagger odd/even parity gently when multiple rings exist so honeycombs interleave cleanly
            if (segs.size() == 1 && count > 1 && remaining > count) {
                const int effectiveCount = count + (isCloseSeg ? 1 : 0);
                const bool wantEven = (r % 2 == 1);
                if (((effectiveCount % 2 == 0) != wantEven) && count - 1 >= 2) {
                    --count;
                }
            }

            const double arcMid = centerDeg + (seg.first + seg.second) * 0.5;
            const double desiredStep = qMax(minAngleStep, qMin(22.0, minAngleStep * 1.08));
            const double effectiveSpan = (count > 1) ? qMin(arcSpanDeg, (count - 1) * desiredStep) : 0.0;
            const double stepDeg = (count > 1) ? (effectiveSpan / (count - 1)) : 0.0;
            const double startDeg = reverseSweep ? (arcMid + effectiveSpan * 0.5) : (arcMid - effectiveSpan * 0.5);
            const double dir = reverseSweep ? -1.0 : 1.0;

            for (int i = 0; i < count && winCursor < totalWins; ++i) {
                const double deg = (count == 1) ? arcMid : (startDeg + dir * stepDeg * i);
                const double rad = qDegreesToRadians(deg);
                const QPointF finalCenter = m_ballCenterGlobal + QPointF(qCos(rad), qSin(rad)) * radius;
                if (!safeBounds.contains(finalCenter)) continue;
                if (!fitsWithoutOverlap(finalCenter, outerDiameter)) continue;
                if (hasReservedClose &&
                    QLineF(finalCenter, reservedCloseCenter).length() < outerDiameter + 3.0) {
                    continue;
                }

                RadialSlotItem item = windowQueue[winCursor++];
                item.ringIndex = r;
                item.finalCenterGlobal = finalCenter;
                item.centerGlobal = (m_mode == FlickFanMode)
                    ? finalCenter
                    : (m_ballCenterGlobal + (finalCenter - m_ballCenterGlobal) * effProg);
                const qreal dNow = (m_mode == FlickFanMode) ? outerDiameter : (outerDiameter * (0.35 + 0.65 * effProg));
                item.rectGlobal = QRectF(item.centerGlobal.x() - dNow * 0.5,
                                         item.centerGlobal.y() - dNow * 0.5,
                                         dNow, dNow);
                m_slots.append(item);
                finalCentersPlaced.append(finalCenter);
                finalDiametersPlaced.append(outerDiameter);
                ++placedInRing;
            }
        }

        if (hasReservedClose) {
            RadialSlotItem closeItem;
            closeItem.kind = RadialSlotItem::ActionSlot;
            closeItem.ringIndex = r;
            closeItem.id = QStringLiteral("close_active");
            closeItem.label = m_owner->actionLabel(closeItem.id);
            populateFixedActionMeta(&closeItem);
            closeItem.finalCenterGlobal = reservedCloseCenter;
            closeItem.centerGlobal = (m_mode == FlickFanMode)
                ? reservedCloseCenter
                : (m_ballCenterGlobal + (reservedCloseCenter - m_ballCenterGlobal) * effProg);
            const qreal dNow = (m_mode == FlickFanMode) ? outerDiameter : (outerDiameter * (0.35 + 0.65 * effProg));
            closeItem.rectGlobal = QRectF(closeItem.centerGlobal.x() - dNow * 0.5,
                                          closeItem.centerGlobal.y() - dNow * 0.5,
                                          dNow, dNow);
            m_slots.append(closeItem);
            finalCentersPlaced.append(reservedCloseCenter);
            finalDiametersPlaced.append(outerDiameter);
            ++placedInRing;
            closePlaced = true;
        }

        if (placedInRing > 0) {
            m_ringRadii.append(radius);
            m_outermostRadius = qMax(m_outermostRadius, radius + halfItem);
            m_activeRingCount = r + 1;
        }
    }
}
