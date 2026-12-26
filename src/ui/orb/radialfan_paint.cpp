#include "floatingball.h"
#include "uiicons.h"
#include "motionpreferences.h"
#include <QFontMetrics>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

void RadialFanOverlay::paintEvent(QPaintEvent *)
{
    if (m_mode == HiddenMode || !m_owner) return;

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QPointF origin = geometry().topLeft();

    // ------------------------------------------------------------------------
    // Mode A: fooView Live Crosshair Aim or Crop Rectangle
    // ------------------------------------------------------------------------
    if (m_mode == CrosshairAimMode || m_mode == CrosshairRectMode) {
        const QPointF localFinger = m_fingerGlobal - origin;

        if (m_mode == CrosshairRectMode) {
            const QPointF localAnchor = m_crosshairAnchorGlobal - origin;
            const QRectF cropRect = QRectF(localAnchor, localFinger).normalized();

            QPainterPath dimPath;
            dimPath.setFillRule(Qt::OddEvenFill);
            dimPath.addRect(QRectF(rect()));
            dimPath.addRoundedRect(cropRect, 4, 4);
            p.fillPath(dimPath, QColor(10, 14, 22, 88));

            p.setPen(QPen(QColor("#5bb4ff"), 2.0));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(cropRect, 4, 4);

            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#ffffff"));
            for (const QPointF &pt : {cropRect.topLeft(), cropRect.topRight(),
                                      cropRect.bottomLeft(), cropRect.bottomRight()}) {
                p.drawEllipse(pt, 4.5, 4.5);
            }

            const QString badgeText = QStringLiteral("%1 × %2 · 松手立即识字 / 贴图 / 复制")
                                          .arg(qRound(cropRect.width()))
                                          .arg(qRound(cropRect.height()));
            QFont f = font();
            f.setPointSize(12);
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            const int bw = p.fontMetrics().horizontalAdvance(badgeText) + 28;
            const qreal by = cropRect.top() > 48 ? cropRect.top() - 38 : cropRect.bottom() + 10;
            const QRectF badge(qBound(8.0, cropRect.center().x() - bw / 2.0, width() - bw - 8.0),
                               qBound(8.0, by, height() - 38.0), bw, 32);
            p.setPen(QPen(QColor(255, 255, 255, 55), 1.0));
            p.setBrush(QColor(18, 22, 30, 232));
            p.drawRoundedRect(badge, 16, 16);
            p.setPen(QColor("#f5f8fd"));
            p.drawText(badge, Qt::AlignCenter, badgeText);
            return;
        }

        // CrosshairAimMode: glowing fooView reticle + 320ms dwell progress arc
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(18, 22, 30, 210));
        p.drawEllipse(localFinger, 26, 26);

        p.setPen(QPen(QColor(255, 255, 255, 65), 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(localFinger, 26, 26);

        if (m_dwellProgress > 0.02) {
            p.setPen(QPen(QColor("#5bb4ff"), 3.2, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(QRectF(localFinger.x() - 26, localFinger.y() - 26, 52, 52),
                      90 * 16, -qRound(m_dwellProgress * 360.0 * 16.0));
        }

        FloatingIcons::draw(p, FloatingIcons::Crosshair,
                            QRectF(localFinger.x() - 14, localFinger.y() - 14, 28, 28),
                            QColor("#7cc8ff"));

        const QString tip = QStringLiteral("停住 0.3 秒直接拉框 · 松手进全屏框选");
        QFont f = font();
        f.setPointSize(11);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        const int tw = p.fontMetrics().horizontalAdvance(tip) + 26;
        const qreal ty = localFinger.y() > 74 ? localFinger.y() - 62 : localFinger.y() + 34;
        const QRectF pill(qBound(8.0, localFinger.x() - tw / 2.0, width() - tw - 8.0), ty, tw, 30);
        p.setPen(QPen(QColor(255, 255, 255, 45), 1.0));
        p.setBrush(QColor(18, 22, 30, 225));
        p.drawRoundedRect(pill, 15, 15);
        p.setPen(QColor("#eef4fc"));
        p.drawText(pill, Qt::AlignCenter, tip);
        return;
    }

    // ------------------------------------------------------------------------
    // Mode B: Multi-Ring Concentric Fan (1..10 Rings, Zero Jagged Black Ring)
    // ------------------------------------------------------------------------
    const qreal reveal = MotionPreferences::reduced() ? 1.0 : qBound(0.0, m_progress, 1.0);
    if (reveal <= 0.01) return;

    const QPointF localBallCenter = m_ballCenterGlobal - origin;
    const bool drilled = !m_drillStack.isEmpty();

    if (drilled) {
        const DrillFrame &top = m_drillStack.last();
        const QPointF centerLocal = top.centerGlobal - origin;
        const QPointF backLocal = top.backGlobal - origin;
        qreal maxR = 96.0;
        for (const RadialSlotItem &s : m_slots) {
            if (s.ringIndex == 1) {
                maxR = qMax(maxR, QLineF(centerLocal, s.centerGlobal - origin).length() + s.rectGlobal.width() * 0.5);
            }
        }
        // Soft circular dark focus backdrop isolating the single drilled ring over any wallpaper
        p.save();
        p.setOpacity(reveal);
        QRadialGradient backdrop(centerLocal, maxR + 34.0);
        backdrop.setColorAt(0.0, QColor(10, 14, 24, 185));
        backdrop.setColorAt(0.68, QColor(10, 14, 24, 140));
        backdrop.setColorAt(0.88, QColor(10, 14, 24, 52));
        backdrop.setColorAt(1.0, QColor(10, 14, 24, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(backdrop);
        p.drawEllipse(centerLocal, maxR + 34.0, maxR + 34.0);

        // Luminous breadcrumb spine connecting ← Backtrack orb -> Drilled Center
        p.setPen(QPen(top.accentColor, 2.6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(backLocal, centerLocal);

        // Crisp short straight radial spokes from Center -> each child orb
        qreal centerR = 22.0;
        for (const RadialSlotItem &s : m_slots) {
            if (s.kind == RadialSlotItem::CenterSlot) { centerR = s.rectGlobal.width() * 0.5; break; }
        }
        for (int i = 0; i < m_slots.size(); ++i) {
            const RadialSlotItem &s = m_slots[i];
            if (s.ringIndex != 1) continue;
            const QPointF targetLocal = s.centerGlobal - origin;
            const QPointF delta = targetLocal - centerLocal;
            const qreal dist = std::hypot(delta.x(), delta.y());
            const qreal targetR = s.rectGlobal.width() * 0.5;
            if (dist <= centerR + targetR + 2.0) continue;
            const QPointF u = delta / dist;
            const bool isHi = (i == m_highlightedSlot);
            QColor spokeColor = isHi ? QColor("#7cc8ff") : top.accentColor;
            spokeColor.setAlpha(isHi ? 225 : 105);
            p.setPen(QPen(spokeColor, isHi ? 2.6 : 1.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(centerLocal + u * (centerR - 0.5), targetLocal - u * (targetR - 0.5));
        }
        p.restore();
    } else {
        // Subtle directional bearing rays from main ball toward notifying windows,
        // notification orbs, or tray_hub when tray/unattributed alerts exist!
        p.save();
        QPen attnPen(QColor(255, 82, 114, 118), 1.8, Qt::DashLine, Qt::RoundCap);
        p.setPen(attnPen);
        const qreal startRim = qMax(m_owner->width(), m_owner->height()) * 0.5 + 2.0;
        bool drewSpecificRay = false;
        for (const RadialSlotItem &s : m_slots) {
            const bool isNotifying =
                (s.kind == RadialSlotItem::AppSlot && (s.app.demandsAttention || s.unreadCount > 0)) ||
                (s.kind == RadialSlotItem::NotificationSlot);
            if (isNotifying) {
                drewSpecificRay = true;
                const QPointF targetLocal = s.centerGlobal - origin;
                const QPointF vec = targetLocal - localBallCenter;
                const qreal len = std::hypot(vec.x(), vec.y());
                if (len > startRim + s.rectGlobal.width() * 0.5) {
                    const QPointF u = vec / len;
                    p.drawLine(localBallCenter + u * startRim,
                               targetLocal - u * (s.rectGlobal.width() * 0.52));
                }
            }
        }
        const SystemStatusSnapshot &stNow = m_owner->statusMonitor()->snapshot();
        if (stNow.trayNeedsAttention || (stNow.unreadNotifications > 0 && !drewSpecificRay)) {
            for (const RadialSlotItem &s : m_slots) {
                if (s.ringIndex == 0 && s.id == QLatin1String("tray_hub")) {
                    const QPointF targetLocal = s.centerGlobal - origin;
                    const QPointF vec = targetLocal - localBallCenter;
                    const qreal len = std::hypot(vec.x(), vec.y());
                    if (len > startRim + s.rectGlobal.width() * 0.5) {
                        const QPointF u = vec / len;
                        p.drawLine(localBallCenter + u * startRim,
                                   targetLocal - u * (s.rectGlobal.width() * 0.52));
                    }
                    break;
                }
            }
        }
        if (m_mode == FlickFanMode && m_highlightedSlot >= 0 && m_highlightedSlot < m_slots.size()) {
            const QPointF slotLocal = m_slots[m_highlightedSlot].centerGlobal - origin;
            const QColor rayColor = (m_slots[m_highlightedSlot].id == QLatin1String("close_active"))
                ? QColor(255, 95, 87, 200)
                : QColor(102, 188, 255, 175);
            p.setPen(QPen(rayColor, 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(localBallCenter, slotLocal);
        }
        p.restore();
    }

    paintSlots(p, origin, reveal);

    // Floating callout pill ONLY when pointing/hovering/sliding onto a slot!
    const QString rawLabelText = activeLabelText();
    if (!rawLabelText.isEmpty()) {
        const QRectF pill = labelPillRectLocal();
        if (!pill.isEmpty()) {
            QFont f = font();
            f.setPointSize(12);
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            const QFontMetrics fm(f);
            const QString elided = fm.elidedText(rawLabelText, Qt::ElideRight, qMax(80, int(pill.width()) - 24));
            const bool closeHover = (m_highlightedSlot >= 0 && m_highlightedSlot < m_slots.size() &&
                                     m_slots[m_highlightedSlot].id == QLatin1String("close_active"));
            p.setPen(QPen(closeHover ? QColor(255, 95, 87, 165) : QColor(255, 255, 255, 55), closeHover ? 1.2 : 1.0));
            p.setBrush(QColor(18, 22, 30, 232));
            p.drawRoundedRect(pill, 16, 16);
            p.setPen(QColor("#f5f8fd"));
            p.drawText(pill, Qt::AlignCenter, elided);
        }
    }
}
