#include "floatingball.h"
#include "uiicons.h"
#include "motionpreferences.h"
#include <QPainter>

namespace {

FloatingIcons::Icon iconForAction(const QString &id)
{
    if (id == QLatin1String("back")) return FloatingIcons::Back;
    if (id == QLatin1String("forward")) return FloatingIcons::Forward;
    if (id == QLatin1String("overview")) return FloatingIcons::Overview;
    if (id == QLatin1String("desktop") || id == QLatin1String("minimize_all")) return FloatingIcons::Desktop;
    if (id == QLatin1String("crosshair") || id == QLatin1String("capture")) return FloatingIcons::Crosshair;
    if (id == QLatin1String("clipboard")) return FloatingIcons::Clipboard;
    if (id == QLatin1String("deck")) return FloatingIcons::Deck;
    if (id == QLatin1String("paste")) return FloatingIcons::Paste;
    if (id == QLatin1String("copy")) return FloatingIcons::Copy;
    if (id == QLatin1String("record")) return FloatingIcons::Record;
    if (id == QLatin1String("ime")) return FloatingIcons::Globe;
    if (id == QLatin1String("terminal")) return FloatingIcons::Terminal;
    if (id == QLatin1String("browser")) return FloatingIcons::Browser;
    if (id == QLatin1String("home")) return FloatingIcons::Folder;
    if (id == QLatin1String("downloads")) return FloatingIcons::Downloads;
    if (id == QLatin1String("trash")) return FloatingIcons::Trash;
    if (id == QLatin1String("tray_hub")) return FloatingIcons::TrayHub;
    if (id == QLatin1String("sys_hub")) return FloatingIcons::SystemHub;
    if (id == QLatin1String("win_hub")) return FloatingIcons::WindowsHub;
    if (id == QLatin1String("tools_hub")) return FloatingIcons::ToolsHub;
    if (id == QLatin1String("launcher")) return FloatingIcons::Launcher;
    if (id == QLatin1String("close_active")) return FloatingIcons::Close;
    if (id == QLatin1String("sys_wifi")) return FloatingIcons::Wifi;
    if (id == QLatin1String("sys_bluetooth")) return FloatingIcons::Bluetooth;
    if (id == QLatin1String("sys_mihomo")) return FloatingIcons::Proxy;
    if (id == QLatin1String("sys_dnd") || id == QLatin1String("notifications")) return FloatingIcons::Bell;
    if (id == QLatin1String("sys_nightlight")) return FloatingIcons::Moon;
    if (id == QLatin1String("sys_power")) return FloatingIcons::Bolt;
    if (id == QLatin1String("sys_display")) return FloatingIcons::Desktop;
    if (id == QLatin1String("sys_audio")) return FloatingIcons::Volume;
    if (id == QLatin1String("sys_lock")) return FloatingIcons::Lock;
    if (id == QLatin1String("sys_sleep")) return FloatingIcons::Power;
    if (id == QLatin1String("sys_settings")) return FloatingIcons::Settings;
    return FloatingIcons::Orb;
}

void drawRedBadgePill(QPainter &p, const QPointF &center, int count, const QFont &baseFont)
{
    p.save();
    const bool showNum = count > 1;
    const QString text = count > 9 ? QStringLiteral("9+") : QString::number(count);
    const qreal glowR = showNum ? 11.5 : 8.2;
    QRadialGradient glow(center, glowR);
    glow.setColorAt(0.0, QColor(255, 68, 102, 235));
    glow.setColorAt(1.0, QColor(255, 68, 102, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(glow);
    p.drawEllipse(center, glowR, glowR);

    if (showNum) {
        const qreal pillW = text.size() > 1 ? 18.0 : 14.5;
        const qreal pillH = 14.5;
        const QRectF r(center.x() - pillW * 0.5, center.y() - pillH * 0.5, pillW, pillH);
        p.setBrush(QColor("#ff3b5c"));
        p.setPen(QPen(QColor("#ffffff"), 1.2));
        p.drawRoundedRect(r, pillH * 0.5, pillH * 0.5);

        QFont f = baseFont;
        f.setPixelSize(9);
        f.setWeight(QFont::Bold);
        p.setFont(f);
        p.setPen(QColor("#ffffff"));
        p.drawText(r, Qt::AlignCenter, text);
    } else {
        p.setBrush(QColor("#ff3b5c"));
        p.setPen(QPen(QColor("#ffffff"), 1.2));
        p.drawEllipse(center, 4.6, 4.6);
    }
    p.restore();
}

} // namespace

void RadialFanOverlay::paintSlots(QPainter &p, const QPointF &origin, qreal reveal)
{
    // Draw all active ring slots (draw highlighted slot last so dense fisheye magnification never clips!)
    QList<int> drawOrder;
    drawOrder.reserve(m_slots.size());
    for (int i = 0; i < m_slots.size(); ++i) {
        if (i != m_highlightedSlot) drawOrder.append(i);
    }
    if (m_highlightedSlot >= 0 && m_highlightedSlot < m_slots.size()) {
        drawOrder.append(m_highlightedSlot);
    }

    for (int i : drawOrder) {
        const RadialSlotItem &item = m_slots[i];
        QRectF slotRect = item.rectGlobal.translated(-origin);
        const bool selected = (i == m_highlightedSlot);
        if (selected && !MotionPreferences::reduced() && (item.kind == RadialSlotItem::AppSlot ||
                         item.kind == RadialSlotItem::NotificationSlot ||
                         item.id == QLatin1String("close_active")) &&
            slotRect.width() < 44.0) {
            const qreal grown = qMin(48.0, slotRect.width() * 1.28);
            const QPointF sc = slotRect.center();
            slotRect = QRectF(sc.x() - grown * 0.5, sc.y() - grown * 0.5, grown, grown);
        }
        const qreal ringAlphaFactor = item.ringIndex == 0 ? 1.0 : qMax(0.90, 0.98 - item.ringIndex * 0.012);
        const qreal alpha = (selected ? 0.99 : m_owner->activeOpacity() * ringAlphaFactor) * reveal;

        p.save();
        p.setOpacity(alpha);

        if (item.kind == RadialSlotItem::BackSlot) {
            const QRectF face = slotRect.adjusted(1.5, 1.5, -1.5, -1.5);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 62));
            p.drawEllipse(face.translated(0, 1.6));
            QLinearGradient grad(face.topLeft(), face.bottomRight());
            if (selected) {
                grad.setColorAt(0.0, QColor(245, 158, 11, 245));
                grad.setColorAt(1.0, QColor(180, 83, 9, 248));
            } else {
                grad.setColorAt(0.0, QColor(64, 48, 24, 236));
                grad.setColorAt(1.0, QColor(32, 24, 14, 244));
            }
            p.setBrush(grad);
            p.setPen(QPen(QColor("#fbbf24"), selected ? 2.2 : 1.5));
            p.drawEllipse(face);
            const qreal iconDim = face.width() * 0.48;
            FloatingIcons::draw(p, FloatingIcons::Back,
                                QRectF(face.center().x() - iconDim * 0.5, face.center().y() - iconDim * 0.5, iconDim, iconDim),
                                selected ? QColor("#ffffff") : QColor("#fcd34d"));
        } else if (item.kind == RadialSlotItem::CenterSlot) {
            const QRectF face = slotRect.adjusted(1.4, 1.4, -1.4, -1.4);
            const QColor accent = item.accentColor.isValid() ? item.accentColor : QColor("#7cc8ff");
            QLinearGradient grad(face.topLeft(), face.bottomRight());
            QColor hi = accent; hi.setAlpha(210);
            QColor lo = accent.darker(190); lo.setAlpha(242);
            grad.setColorAt(0.0, hi);
            grad.setColorAt(1.0, lo);
            p.setBrush(grad);
            p.setPen(QPen(accent.lighter(120), 1.9));
            p.drawEllipse(face);
            QFont f = font();
            f.setPixelSize(qRound(face.width() * (item.shortLabel.size() <= 2 ? 0.34 : 0.25)));
            f.setWeight(QFont::Bold);
            p.setFont(f);
            p.setPen(QColor("#ffffff"));
            p.drawText(face, Qt::AlignCenter, item.shortLabel);
        } else if (item.kind == RadialSlotItem::TrayMenuSlot) {
            const QRectF face = slotRect.adjusted(1.6, 1.6, -1.6, -1.6);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 56));
            p.drawEllipse(face.translated(0, 1.6));
            QLinearGradient grad(face.topLeft(), face.bottomRight());
            if (selected || item.toggleActive) {
                grad.setColorAt(0.0, QColor(42, 112, 186, 245));
                grad.setColorAt(1.0, QColor(24, 62, 118, 248));
            } else {
                grad.setColorAt(0.0, QColor(36, 44, 58, 236));
                grad.setColorAt(1.0, QColor(18, 23, 33, 242));
            }
            p.setBrush(grad);
            p.setPen(QPen(selected ? QColor("#7cc8ff") : QColor(102, 217, 255, 130), selected ? 2.0 : 1.2));
            p.drawEllipse(face);
            if (!item.trayMenuEntry.icon.isNull()) {
                const qreal iconDim = face.width() * 0.56;
                item.trayMenuEntry.icon.paint(&p, QRectF(face.center().x() - iconDim * 0.5,
                                                         face.center().y() - iconDim * 0.5, iconDim, iconDim).toAlignedRect(),
                                              Qt::AlignCenter);
            } else {
                QFont f = font();
                f.setPixelSize(qRound(face.width() * 0.30));
                f.setWeight(QFont::DemiBold);
                p.setFont(f);
                p.setPen(QColor("#f2f6fc"));
                p.drawText(face, Qt::AlignCenter, item.shortLabel.left(2));
            }
        } else if (item.kind == RadialSlotItem::TraySlot) {
            // Branched System Tray orb: frosted obsidian circular capsule + real SNI icon
            const QRectF face = slotRect.adjusted(1.6, 1.6, -1.6, -1.6);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 56));
            p.drawEllipse(face.translated(0, 1.6));

            QLinearGradient grad(face.topLeft(), face.bottomRight());
            if (selected) {
                grad.setColorAt(0.0, QColor(42, 112, 186, 248));
                grad.setColorAt(1.0, QColor(24, 62, 118, 248));
            } else if (item.toggleActive) {
                grad.setColorAt(0.0, QColor(92, 28, 46, 240));
                grad.setColorAt(1.0, QColor(42, 18, 28, 244));
            } else {
                grad.setColorAt(0.0, QColor(36, 44, 58, 236));
                grad.setColorAt(1.0, QColor(18, 23, 33, 242));
            }
            p.setBrush(grad);
            const QColor border = selected ? QColor("#7cc8ff")
                : (item.toggleActive ? QColor("#ff5272") : QColor(102, 217, 255, 115));
            p.setPen(QPen(border, (selected || item.toggleActive) ? 2.0 : 1.2));
            p.drawEllipse(face);

            const qreal iconDim = face.width() * 0.62;
            const QRectF iconRect(face.center().x() - iconDim * 0.5, face.center().y() - iconDim * 0.5,
                                  iconDim, iconDim);
            if (!item.trayItem.icon.isNull()) {
                item.trayItem.icon.paint(&p, iconRect.toAlignedRect(), Qt::AlignCenter);
            } else {
                FloatingIcons::draw(p, FloatingIcons::TrayHub, iconRect.adjusted(3, 3, -3, -3), QColor("#8ad0ff"));
            }
            if (item.toggleActive || item.unreadCount > 0) {
                drawRedBadgePill(p, QPointF(face.right() - 5.5, face.top() + 5.5),
                                 qMax(1, item.unreadCount), font());
            }
        } else if (item.kind == RadialSlotItem::NotificationSlot) {
            // Unread background/tray/system notification orb: warm coral halo + glass ring + real app icon + count badge
            const QPointF c = slotRect.center();
            const qreal haloRadius = slotRect.width() * (selected ? 0.74 : 0.68);
            QRadialGradient halo(c, haloRadius);
            if (selected) {
                halo.setColorAt(0.00, QColor(255, 82, 114, 220));
                halo.setColorAt(0.50, QColor(210, 46, 84, 130));
                halo.setColorAt(1.00, QColor(180, 30, 68, 0));
            } else {
                halo.setColorAt(0.00, QColor(255, 77, 109, 175));
                halo.setColorAt(0.54, QColor(168, 36, 68, 92));
                halo.setColorAt(1.00, QColor(120, 24, 48, 0));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(halo);
            p.drawEllipse(c, haloRadius, haloRadius);

            const QRectF face = slotRect.adjusted(1.8, 1.8, -1.8, -1.8);
            QLinearGradient grad(face.topLeft(), face.bottomRight());
            grad.setColorAt(0.0, selected ? QColor(126, 36, 62, 246) : QColor(72, 26, 42, 238));
            grad.setColorAt(1.0, selected ? QColor(74, 20, 38, 248) : QColor(30, 16, 26, 244));
            p.setBrush(grad);
            p.setPen(QPen(selected ? QColor("#ff8fa3") : QColor("#ff5272"), selected ? 2.1 : 1.7));
            p.drawEllipse(face);

            const qreal iconDim = face.width() * 0.66;
            const QRectF iconRect(c.x() - iconDim * 0.5, c.y() - iconDim * 0.5, iconDim, iconDim);
            if (!item.notificationItem.icon.isNull()) {
                item.notificationItem.icon.paint(&p, iconRect.toAlignedRect(), Qt::AlignCenter);
            } else {
                FloatingIcons::draw(p, FloatingIcons::Bell, iconRect.adjusted(4, 4, -4, -4), QColor("#ffe4e6"));
            }

            drawRedBadgePill(p, QPointF(slotRect.right() - slotRect.width() * 0.14,
                                        slotRect.top() + slotRect.height() * 0.14),
                             qMax(1, item.unreadCount), font());
        } else if (item.kind == RadialSlotItem::SystemSlot) {
            // Branched KDE System Control orb (iOS/KDE Control Center tactile toggle glass)
            const QRectF face = slotRect.adjusted(1.6, 1.6, -1.6, -1.6);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 56));
            p.drawEllipse(face.translated(0, 1.6));

            const QColor accent = item.accentColor.isValid() ? item.accentColor : QColor("#9aa8ff");
            QLinearGradient grad(face.topLeft(), face.bottomRight());
            if (selected) {
                QColor hi = accent.lighter(118); hi.setAlpha(246);
                QColor lo = accent.darker(140); lo.setAlpha(248);
                grad.setColorAt(0.0, hi);
                grad.setColorAt(1.0, lo);
            } else if (item.toggleActive) {
                QColor hi = accent; hi.setAlpha(185);
                QColor lo = accent.darker(185); lo.setAlpha(232);
                grad.setColorAt(0.0, hi);
                grad.setColorAt(1.0, lo);
            } else {
                grad.setColorAt(0.0, QColor(36, 42, 56, 234));
                grad.setColorAt(1.0, QColor(18, 22, 32, 242));
            }
            p.setBrush(grad);
            const QColor border = (selected || item.toggleActive) ? accent : QColor(154, 168, 255, 96);
            p.setPen(QPen(border, (selected || item.toggleActive) ? 1.9 : 1.1));
            p.drawEllipse(face);

            const qreal iconDim = face.width() * 0.48;
            const QRectF iconRect(face.center().x() - iconDim * 0.5, face.center().y() - iconDim * 0.5,
                                  iconDim, iconDim);
            const QColor ink = (selected || item.toggleActive) ? QColor("#ffffff") : accent;
            FloatingIcons::draw(p, iconForAction(item.id), iconRect, ink);
        } else if (item.kind == RadialSlotItem::AppSlot) {
            // Borderless large App Icon floating over a soft diffused circular radial-gradient halo
            // that cleanly separates the icon from light/dark desktop backgrounds without a hard circle!
            const QPointF c = slotRect.center();
            const qreal haloRadius = slotRect.width() * (selected ? 0.72 : 0.66);
            QRadialGradient halo(c, haloRadius);
            if (selected) {
                halo.setColorAt(0.00, QColor(68, 152, 255, 215));
                halo.setColorAt(0.46, QColor(42, 114, 224, 138));
                halo.setColorAt(0.76, QColor(28, 82, 178, 46));
                halo.setColorAt(1.00, QColor(20, 60, 140, 0));
            } else if (item.app.demandsAttention || item.unreadCount > 0) {
                halo.setColorAt(0.00, QColor(255, 77, 109, 195));
                halo.setColorAt(0.48, QColor(196, 42, 74, 118));
                halo.setColorAt(0.78, QColor(140, 24, 52, 38));
                halo.setColorAt(1.00, QColor(120, 20, 44, 0));
            } else if (item.app.active) {
                halo.setColorAt(0.00, QColor(36, 98, 186, 178));
                halo.setColorAt(0.50, QColor(18, 44, 88, 112));
                halo.setColorAt(0.80, QColor(14, 24, 44, 34));
                halo.setColorAt(1.00, QColor(12, 16, 24, 0));
            } else {
                halo.setColorAt(0.00, QColor(14, 18, 26, 172));
                halo.setColorAt(0.48, QColor(14, 18, 26, 116));
                halo.setColorAt(0.78, QColor(14, 18, 26, 36));
                halo.setColorAt(1.00, QColor(14, 18, 26, 0));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(halo);
            p.drawEllipse(c, haloRadius, haloRadius);

            // Crisp, larger native app icon
            const qreal iconDim = slotRect.width() * 0.84;
            const qreal yShift = item.app.running ? -2.0 : 0.0;
            const QRectF iconRect(c.x() - iconDim * 0.5, c.y() - iconDim * 0.5 + yShift, iconDim, iconDim);
            if (!item.app.icon.isNull()) {
                item.app.icon.paint(&p, iconRect.toAlignedRect(), Qt::AlignCenter);
            } else {
                FloatingIcons::draw(p, FloatingIcons::Orb, iconRect.adjusted(6, 6, -6, -6), QColor("#dce8f8"));
            }

            // Glowing live Dock indicator dot directly beneath running apps
            if (item.app.running) {
                const QPointF dotPos(c.x(), iconRect.bottom() + 3.2);
                QRadialGradient dotGlow(dotPos, 5.5);
                dotGlow.setColorAt(0.0, item.app.active ? QColor(120, 206, 255, 220) : QColor(240, 246, 255, 195));
                dotGlow.setColorAt(1.0, QColor(120, 206, 255, 0));
                p.setBrush(dotGlow);
                p.drawEllipse(dotPos, 5.5, 5.5);
                p.setBrush(item.app.active ? QColor("#78ceff") : QColor(244, 248, 255, 240));
                p.drawEllipse(dotPos, item.app.active ? 2.5 : 2.0, item.app.active ? 2.5 : 2.0);
            }

            // Unread message / demandsAttention badge pill on top-right of window orb!
            if (item.app.demandsAttention || item.unreadCount > 0) {
                drawRedBadgePill(p, QPointF(slotRect.right() - slotRect.width() * 0.14,
                                            slotRect.top() + slotRect.height() * 0.14),
                                 qMax(1, item.unreadCount), font());
            }
        } else if (item.id == QLatin1String("close_active")) {
            // Fixed Ring-1 tail "Close Active Window" crimson frosted glass orb:
            // distinct macOS-inspired red accent with soft aura so it stands apart from open apps.
            const QPointF c = slotRect.center();
            const qreal haloRadius = slotRect.width() * (selected ? 0.72 : 0.64);
            QRadialGradient halo(c, haloRadius);
            if (selected) {
                halo.setColorAt(0.00, QColor(255, 95, 87, 210));
                halo.setColorAt(0.50, QColor(217, 56, 50, 118));
                halo.setColorAt(1.00, QColor(180, 34, 34, 0));
            } else {
                halo.setColorAt(0.00, QColor(188, 46, 54, 128));
                halo.setColorAt(0.55, QColor(110, 24, 32, 58));
                halo.setColorAt(1.00, QColor(80, 16, 24, 0));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(halo);
            p.drawEllipse(c, haloRadius, haloRadius);

            const QRectF face = slotRect.adjusted(1.8, 1.8, -1.8, -1.8);
            p.setBrush(QColor(0, 0, 0, 56));
            p.drawEllipse(face.translated(0, 1.6));

            QLinearGradient grad(face.topLeft(), face.bottomRight());
            if (selected) {
                grad.setColorAt(0.0, QColor(255, 95, 87, 248));
                grad.setColorAt(1.0, QColor(212, 48, 44, 250));
            } else {
                grad.setColorAt(0.0, QColor(152, 42, 48, 240));
                grad.setColorAt(1.0, QColor(78, 22, 28, 246));
            }
            p.setBrush(grad);
            p.setPen(QPen(selected ? QColor("#ffaaa4") : QColor(255, 108, 98, 210), selected ? 2.1 : 1.5));
            p.drawEllipse(face);

            const qreal iconDim = face.width() * 0.56;
            const QRectF iconRect(face.center().x() - iconDim * 0.5,
                                  face.center().y() - iconDim * 0.5,
                                  iconDim, iconDim);
            FloatingIcons::draw(p, FloatingIcons::Close, iconRect,
                                selected ? QColor("#ffffff") : QColor("#ffe4e2"));
        } else {
            // Inner rings (Ring 1 & Ring 2): tactile obsidian glass quick-action spheres
            // Special styling for KWin virtual desktop slots (vdesk1..vdesk4 -> 広/栞/発/伝)
            int vdeskIdx = -1;
            if (item.id.startsWith(QLatin1String("vdesk")) && item.id.size() == 6) {
                vdeskIdx = item.id.at(5).digitValue() - 1;
            }
            static const QColor kVDeskColors[4]{
                QColor("#5b9fea"), // 広 (Daily)
                QColor("#65bd8a"), // 栞 (Notes)
                QColor("#e6a35c"), // 発 (Dev/Terminal)
                QColor("#b18ae3")  // 伝 (Comms)
            };
            static const QString kVDeskFallbackGlyphs[4]{
                QStringLiteral("広"), QStringLiteral("栞"), QStringLiteral("発"), QStringLiteral("伝")
            };
            bool isCurrentVDesk = false;
            QString vdeskGlyph;
            QColor vdeskColor = QColor("#f2f6fc");
            if (vdeskIdx >= 0 && vdeskIdx < 4) {
                vdeskColor = kVDeskColors[vdeskIdx];
                vdeskGlyph = kVDeskFallbackGlyphs[vdeskIdx];
                const auto &vds = m_owner->statusMonitor()->snapshot().virtualDesktops;
                if (vdeskIdx < vds.size()) {
                    if (!vds[vdeskIdx].name.isEmpty()) vdeskGlyph = vds[vdeskIdx].name;
                    isCurrentVDesk = vds[vdeskIdx].current;
                }
            }

            const QRectF face = slotRect.adjusted(1.8, 1.8, -1.8, -1.8);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 50));
            p.drawEllipse(face.translated(0, 1.6));

            QLinearGradient grad(face.topLeft(), face.bottomRight());
            if (selected) {
                grad.setColorAt(0.0, QColor(42, 92, 166, 246));
                grad.setColorAt(1.0, QColor(24, 54, 108, 248));
            } else if (isCurrentVDesk) {
                QColor tinted = vdeskColor;
                tinted.setAlpha(72);
                grad.setColorAt(0.0, tinted);
                grad.setColorAt(1.0, QColor(22, 26, 36, 242));
            } else if (item.ringIndex == 1) {
                grad.setColorAt(0.0, QColor(38, 43, 54, 226));
                grad.setColorAt(1.0, QColor(19, 22, 30, 236));
            } else {
                grad.setColorAt(0.0, QColor(44, 48, 58, 234));
                grad.setColorAt(1.0, QColor(22, 25, 33, 242));
            }
            p.setBrush(grad);
            const QColor ringPenColor = selected ? QColor("#7cc8ff")
                : (isCurrentVDesk ? vdeskColor
                   : (item.isBranchHub ? QColor(item.accentColor.red(), item.accentColor.green(), item.accentColor.blue(), 145)
                      : QColor(255, 255, 255, 56)));
            p.setPen(QPen(ringPenColor, (selected || isCurrentVDesk) ? 2.0 : 1.2));
            p.drawEllipse(face);

            if (vdeskIdx >= 0 && vdeskIdx < 4) {
                QFont f = font();
                f.setPixelSize(qRound(face.width() * 0.44));
                f.setWeight(isCurrentVDesk ? QFont::Bold : QFont::DemiBold);
                p.setFont(f);
                p.setPen(selected ? QColor("#ffffff") : vdeskColor);
                p.drawText(face.translated(0, isCurrentVDesk ? -1.5 : 0.0), Qt::AlignCenter, vdeskGlyph);
                if (isCurrentVDesk) {
                    p.setPen(Qt::NoPen);
                    p.setBrush(vdeskColor);
                    const qreal barW = face.width() * 0.32;
                    p.drawRoundedRect(QRectF(face.center().x() - barW * 0.5, face.bottom() - 6.5, barW, 2.4), 1.2, 1.2);
                }
            } else {
                const qreal iconDim = face.width() * 0.48;
                const QRectF iconRect(face.center().x() - iconDim * 0.5,
                                      face.center().y() - iconDim * 0.5,
                                      iconDim, iconDim);
                QColor ink = selected ? QColor("#ffffff") : (item.accentColor.isValid() ? item.accentColor : QColor("#f2f6fc"));
                if (!selected && !item.accentColor.isValid()) {
                    if (item.id == QLatin1String("crosshair")) ink = QColor("#8ad0ff");
                    else if (item.id == QLatin1String("launcher")) ink = QColor("#7cc8ff");
                    else if (item.id == QLatin1String("downloads")) ink = QColor("#86e0b8");
                    else if (item.id == QLatin1String("trash")) ink = QColor("#ff9dad");
                }
                FloatingIcons::draw(p, iconForAction(item.id), iconRect, ink);

                if (item.id == QLatin1String("tray_hub")) {
                    const SystemStatusSnapshot &stHub = m_owner->statusMonitor()->snapshot();
                    if (stHub.trayNeedsAttention || stHub.unreadNotifications > 0) {
                        drawRedBadgePill(p, QPointF(face.right() - 4.5, face.top() + 4.5),
                                         qMax(1, stHub.unreadNotifications), font());
                    }
                } else if (item.id == QLatin1String("notifications") && item.unreadCount > 0) {
                    drawRedBadgePill(p, QPointF(face.right() - 4.5, face.top() + 4.5),
                                     item.unreadCount, font());
                }
            }
        }

        p.restore();
    }
}
