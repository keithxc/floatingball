#include "floatingball.h"
#include <QFontMetrics>
#include <QLineF>
#include <QRegion>
#include <QWindow>
#include <QtMath>
#include <cmath>

namespace {

double normalizeAngleDeg(double deg)
{
    while (deg <= -180.0) deg += 360.0;
    while (deg > 180.0) deg -= 360.0;
    return deg;
}

double angularDistanceDeg(double a, double b)
{
    return qAbs(normalizeAngleDeg(a - b));
}

} // namespace

QList<qreal> RadialFanOverlay::computeAttentionAnglesRad()
{
    QList<qreal> angles;
    if (!m_owner) return angles;

    // Ensure root layout target positions match the exact current screen & open windows
    const QList<DrillFrame> savedDrill = m_drillStack;
    const qreal savedProg = m_progress;
    m_drillStack.clear();
    m_progress = 1.0;
    recomputeFanLayout();

    const SystemStatusSnapshot &st = m_owner->statusMonitor()->snapshot();
    bool hasWindowAttention = false;
    qreal trayHubAngle = 0.0;
    bool hasTrayHub = false;

    auto addUniqueAngle = [&](qreal rad) {
        for (qreal existing : angles) {
            const double diff = angularDistanceDeg(qRadiansToDegrees(existing), qRadiansToDegrees(rad));
            if (diff < 6.0) return;
        }
        angles.append(rad);
    };

    for (const RadialSlotItem &s : m_slots) {
        const QPointF target = s.finalCenterGlobal.isNull() ? s.centerGlobal : s.finalCenterGlobal;
        const qreal rad = std::atan2(target.y() - m_ballCenterGlobal.y(),
                                     target.x() - m_ballCenterGlobal.x());
        if ((s.kind == RadialSlotItem::AppSlot && (s.app.demandsAttention || s.unreadCount > 0)) ||
            s.kind == RadialSlotItem::NotificationSlot) {
            hasWindowAttention = true;
            addUniqueAngle(rad);
        } else if (s.ringIndex == 0 && s.id == QLatin1String("tray_hub")) {
            hasTrayHub = true;
            trayHubAngle = rad;
        }
    }

    if (st.trayNeedsAttention || (st.unreadNotifications > 0 && !hasWindowAttention)) {
        if (hasTrayHub) {
            addUniqueAngle(trayHubAngle);
        } else {
            // Fallback: point directly inward from the docked screen edge
            double fallbackDeg = 180.0;
            if (m_owner->dockSide() == FloatingBall::DockLeft) fallbackDeg = 0.0;
            else if (m_owner->dockSide() == FloatingBall::DockTop) fallbackDeg = 90.0;
            else if (m_owner->dockSide() == FloatingBall::DockBottom) fallbackDeg = -90.0;
            addUniqueAngle(qDegreesToRadians(fallbackDeg));
        }
    }

    m_drillStack = savedDrill;
    m_progress = savedProg;
    if (m_mode == TapFanMode || m_mode == FlickFanMode) {
        recomputeFanLayout();
    }
    return angles;
}

QString RadialFanOverlay::activeLabelText() const
{
    // Strictly show text ONLY when pointing/hovering/sliding onto a specific orb!
    if (m_highlightedSlot < 0 || m_highlightedSlot >= m_slots.size()) {
        return {};
    }
    const RadialSlotItem &item = m_slots[m_highlightedSlot];
    QString text = item.label;
    if (item.kind == RadialSlotItem::AppSlot) {
        if (item.unreadCount > 0 && !item.notificationPreview.isEmpty()) {
            const QString cnt = item.unreadCount > 1
                ? QStringLiteral(" (%1条)").arg(item.unreadCount)
                : QString();
            text = item.app.name + QStringLiteral(" · 🔴%1 ").arg(cnt) + item.notificationPreview;
        } else if (item.app.demandsAttention) {
            text += QStringLiteral(" · 🔴 新消息");
        } else if (item.app.active) {
            text += QStringLiteral(" · 当前");
        } else if (item.app.minimized) {
            text += QStringLiteral(" · 最小化");
        }
    } else if (item.kind == RadialSlotItem::NotificationSlot) {
        const QString cnt = item.unreadCount > 1
            ? QStringLiteral("%1条未读").arg(item.unreadCount)
            : QStringLiteral("未读消息");
        text = item.notificationPreview.isEmpty()
            ? QStringLiteral("%1 · 🔴 %2").arg(item.label, cnt)
            : QStringLiteral("%1 · 🔴 %2 · %3").arg(item.label, cnt, item.notificationPreview);
    } else if (item.kind == RadialSlotItem::TraySlot) {
        if (!item.notificationPreview.isEmpty()) {
            text += QStringLiteral(" · 🔴 ") + item.notificationPreview;
        } else if (item.toggleActive) {
            text += QStringLiteral(" · 🔴 有新提醒");
        }
    } else if (item.kind == RadialSlotItem::TrayMenuSlot) {
        text = item.trayItem.title + QStringLiteral(" › ") + item.label;
    } else if (item.id == QLatin1String("close_active") && m_owner) {
        const QList<DockAppEntry> openWins = m_owner->dockModel()->openWindows();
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
        if (target && !target->name.trimmed().isEmpty()) {
            text = QStringLiteral("关闭当前 · ") + target->name.trimmed();
        } else {
            text = QStringLiteral("关闭当前窗口");
        }
    } else if (item.id == QLatin1String("tray_hub") && m_owner) {
        const SystemStatusSnapshot &st = m_owner->statusMonitor()->snapshot();
        if (st.unreadNotifications > 0) {
            text = QStringLiteral("托盘与通知（%1 条未读） ›").arg(st.unreadNotifications);
        } else if (st.trayNeedsAttention) {
            text = QStringLiteral("托盘与通知（有新提醒） ›");
        } else if (!text.endsWith(QStringLiteral("›"))) {
            text += QStringLiteral(" ›");
        }
    } else if (item.isBranchHub && !text.endsWith(QStringLiteral("›"))) {
        text += QStringLiteral(" ›");
    }
    return text;
}

QRectF RadialFanOverlay::labelPillRectLocal() const
{
    const QString rawText = activeLabelText();
    if (rawText.isEmpty() || m_slots.isEmpty() ||
        m_highlightedSlot < 0 || m_highlightedSlot >= m_slots.size()) {
        return {};
    }

    QFont f = font();
    f.setPointSize(12);
    f.setWeight(QFont::DemiBold);
    const QFontMetrics fm(f);
    const int maxTextW = qMax(120, qMin(width() - 56, 440));
    const QString text = fm.elidedText(rawText, Qt::ElideRight, maxTextW);
    const int pw = qMin(width() - 20, fm.horizontalAdvance(text) + 28);
    const QPointF origin = geometry().topLeft();

    if (m_mode == FlickFanMode) {
        const QPointF fingerLocal = m_fingerGlobal - origin;
        const qreal aboveY = fingerLocal.y() > 64.0 ? (fingerLocal.y() - 56.0) : (fingerLocal.y() + 34.0);
        return QRectF(qBound(8.0, fingerLocal.x() - pw * 0.5, width() - pw - 8.0),
                      qBound(8.0, aboveY, height() - 38.0),
                      pw, 32.0);
    }
    const QRectF slotLocal = m_slots[m_highlightedSlot].rectGlobal.translated(-origin);
    const qreal aboveY = slotLocal.top() > 44.0 ? (slotLocal.top() - 36.0) : (slotLocal.bottom() + 8.0);
    return QRectF(qBound(8.0, slotLocal.center().x() - pw * 0.5, width() - pw - 8.0),
                  qBound(8.0, aboveY, height() - 38.0),
                  pw, 32.0);
}

void RadialFanOverlay::updateHitMask()
{
    winId();
    if (m_mode == TapFanMode) {
        setAttribute(Qt::WA_TransparentForMouseEvents, false);
        if (windowHandle()) {
            windowHandle()->setFlag(Qt::WindowTransparentForInput, false);
        }
#ifdef Q_OS_MACOS
        // On macOS, a global non-consuming NSEvent monitor dismisses the fan on
        // outside clicks without swallowing the user's click on desktop windows.
        // Pad slot ellipses generously so halos, fisheye hover zoom, and red badge
        // pills never clip, and cover the full drilled focus backdrop when drilled.
        QRegion region;
        const QPointF origin = geometry().topLeft();
        if (!m_drillStack.isEmpty()) {
            const DrillFrame &top = m_drillStack.last();
            const QPointF centerLocal = top.centerGlobal - origin;
            qreal maxR = 96.0;
            for (const RadialSlotItem &s : m_slots) {
                if (s.ringIndex == 1) {
                    maxR = qMax(maxR, QLineF(centerLocal, s.centerGlobal - origin).length() + s.rectGlobal.width() * 0.5);
                }
            }
            const qreal bdR = maxR + 36.0;
            region += QRegion(QRectF(centerLocal.x() - bdR, centerLocal.y() - bdR, bdR * 2.0, bdR * 2.0).toAlignedRect(),
                              QRegion::Ellipse);
        }
        for (const RadialSlotItem &s : m_slots) {
            const int pad = (s.kind == RadialSlotItem::AppSlot ||
                             s.kind == RadialSlotItem::NotificationSlot ||
                             s.id == QLatin1String("close_active")) ? 16 : 12;
            const QRect local = s.rectGlobal.translated(-origin).toAlignedRect().adjusted(-pad, -pad, pad, pad);
            if (!local.isEmpty())
                region += QRegion(local, QRegion::Ellipse);
        }
        const QRectF pill = labelPillRectLocal();
        if (!pill.isEmpty()) {
            region += QRegion(pill.toAlignedRect().adjusted(-4, -4, 4, 4));
        }
        setMask(region);
#else
        clearMask();
#endif
    } else {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        // Critical on Wayland (LayerShellQt): WA_TransparentForMouseEvents alone only applies
        // within a widget hierarchy; WindowTransparentForInput sets an empty wl_surface input
        // region so mapping RadialFanOverlay in FlickFanMode NEVER steals FloatingBall's grab!
        if (windowHandle()) {
            windowHandle()->setFlag(Qt::WindowTransparentForInput, false);
            windowHandle()->setFlag(Qt::WindowTransparentForInput, true);
        }
#ifdef Q_OS_MACOS
        clearMask();
#endif
    }
}

int RadialFanOverlay::hitSlotAtGlobal(const QPointF &globalPt, bool magneticSector) const
{
    if (m_slots.isEmpty()) return -1;

    // Drilled single-ring level: hit-test relative to top.centerGlobal with dedicated ← corridor!
    if (!m_drillStack.isEmpty()) {
        const DrillFrame &top = m_drillStack.last();
        // 1. Direct circular hit on ← backtrack orb or any child orb (or center in Tap mode)
        int directBest = -1;
        qreal directBestDist = 1e9;
        for (int i = 0; i < m_slots.size(); ++i) {
            if (magneticSector && m_slots[i].kind == RadialSlotItem::CenterSlot) continue;
            const qreal pad = (m_slots[i].kind == RadialSlotItem::BackSlot) ? 10.0 : 8.0;
            const qreal hitR = m_slots[i].rectGlobal.width() * 0.5 + pad;
            const qreal d = QLineF(globalPt, m_slots[i].centerGlobal).length();
            if (d <= hitR && d < directBestDist) {
                directBestDist = d;
                directBest = i;
            }
        }
        if (directBest >= 0) return directBest;
        if (!magneticSector) return -1;

        // 2. Magnetic sector around top.centerGlobal (skipping the 64-deg backtrack corridor toward ←!)
        const QLineF ray(top.centerGlobal, globalPt);
        if (ray.length() < 34.0) return -1;
        const double fingerDeg = qRadiansToDegrees(qAtan2(globalPt.y() - top.centerGlobal.y(),
                                                          globalPt.x() - top.centerGlobal.x()));
        const double backDeg = qRadiansToDegrees(qAtan2(top.backGlobal.y() - top.centerGlobal.y(),
                                                        top.backGlobal.x() - top.centerGlobal.x()));
        if (angularDistanceDeg(fingerDeg, backDeg) < 32.0) return -1;

        int bestSlot = -1;
        double bestDiff = 26.0;
        for (int i = 0; i < m_slots.size(); ++i) {
            if (m_slots[i].ringIndex != 1) continue;
            const QPointF c = m_slots[i].centerGlobal;
            const double slotDeg = qRadiansToDegrees(qAtan2(c.y() - top.centerGlobal.y(),
                                                            c.x() - top.centerGlobal.x()));
            const double diff = angularDistanceDeg(fingerDeg, slotDeg);
            if (diff < bestDiff) {
                bestDiff = diff;
                bestSlot = i;
            }
        }
        return bestSlot;
    }

    const QLineF ray(m_ballCenterGlobal, globalPt);
    const qreal dist = ray.length();
    if (dist < 26.0) return -1;

    // Once the finger/cursor slides past the Ring 0 / Ring 1 midpoint in magnetic slide mode,
    // cleanly release Ring 0 so outward swipes NEVER stick to first-level buttons!
    const bool pastRing0 = magneticSector && m_ringRadii.size() >= 2 &&
        dist >= ((m_ringRadii[0] + m_ringRadii[1]) * 0.5 - 5.0);

    int directBest = -1;
    qreal directBestDist = 1e9;
    for (int i = 0; i < m_slots.size(); ++i) {
        if (pastRing0 && m_slots[i].ringIndex == 0) continue;
        const qreal pad = (m_slots[i].id == QLatin1String("close_active")) ? 3.0 : 6.0;
        const qreal hitR = m_slots[i].rectGlobal.width() * 0.5 + pad;
        const qreal d = QLineF(globalPt, m_slots[i].centerGlobal).length();
        if (d <= hitR && d < directBestDist) {
            directBestDist = d;
            directBest = i;
        }
    }
    if (directBest >= 0) return directBest;
    if (!magneticSector) return -1;

    // Multi-ring magnetic hit at Root:
    // - Inside Ring 0: angular sector match on the 5 fixed buttons.
    // - Past Ring 0: 2D Euclidean Voronoi snap across all outer-ring open windows (ringIndex >= 1),
    //   so partially filled outer rings never create dead zones and Ring 0 never pulls back!
    //   Destructive close_active is excluded from magnetic Voronoi snap so swipes never misfire it.
    if (dist > m_outermostRadius + 40.0) return -1;

    if (pastRing0) {
        int nearestWin = -1;
        qreal nearestDist = 1e9;
        for (int i = 0; i < m_slots.size(); ++i) {
            if (m_slots[i].ringIndex < 1) continue;
            if (m_slots[i].id == QLatin1String("close_active")) continue;
            const qreal maxSnap = qMax(48.0, m_slots[i].rectGlobal.width() * 1.18);
            const qreal d = QLineF(globalPt, m_slots[i].centerGlobal).length();
            if (d <= maxSnap && d < nearestDist) {
                nearestDist = d;
                nearestWin = i;
            }
        }
        return nearestWin;
    }

    const double fingerDeg = qRadiansToDegrees(qAtan2(globalPt.y() - m_ballCenterGlobal.y(),
                                                      globalPt.x() - m_ballCenterGlobal.x()));
    int bestSlot = -1;
    double bestDiff = 34.0;
    for (int i = 0; i < m_slots.size(); ++i) {
        if (m_slots[i].ringIndex != 0) continue;
        const QPointF c = m_slots[i].centerGlobal;
        const double slotDeg = qRadiansToDegrees(qAtan2(c.y() - m_ballCenterGlobal.y(),
                                                        c.x() - m_ballCenterGlobal.x()));
        const double diff = angularDistanceDeg(fingerDeg, slotDeg);
        if (diff < bestDiff) {
            bestDiff = diff;
            bestSlot = i;
        }
    }
    return bestSlot;
}
