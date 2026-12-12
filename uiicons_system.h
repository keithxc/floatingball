#pragma once

#include "uiicons_types.h"

namespace FloatingIcons::Detail {
inline void drawSystem(QPainter &p, Icon icon, const QColor &color, QPainterPath &path)
{
    switch (icon) {
    case Search: {
        p.drawEllipse(QPointF(10.5, 10.5), 6.2, 6.2);
        path.moveTo(15.2, 15.2); path.lineTo(20.2, 20.2);
        break;
    }
    case Downloads: {
        path.moveTo(12.0, 4.0); path.lineTo(12.0, 15.0);
        path.moveTo(7.5, 10.8); path.lineTo(12.0, 15.4); path.lineTo(16.5, 10.8);
        path.moveTo(4.5, 16.5); path.lineTo(4.5, 19.2); path.lineTo(19.5, 19.2); path.lineTo(19.5, 16.5);
        break;
    }
    case Trash: {
        path.moveTo(4.5, 6.8); path.lineTo(19.5, 6.8);
        path.moveTo(9.0, 6.8); path.lineTo(9.5, 4.2); path.lineTo(14.5, 4.2); path.lineTo(15.0, 6.8);
        path.moveTo(6.5, 6.8); path.lineTo(7.5, 19.5); path.lineTo(16.5, 19.5); path.lineTo(17.5, 6.8);
        path.moveTo(10.2, 10.5); path.lineTo(10.5, 16.2);
        path.moveTo(13.8, 10.5); path.lineTo(13.5, 16.2);
        break;
    }
    case TrayHub: {
        // Tray tray/drawer with 3 app dots inside
        p.drawRoundedRect(QRectF(3.5, 5.0, 17.0, 14.0), 3.0, 3.0);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(8.0, 12.0), 1.6, 1.6);
        p.drawEllipse(QPointF(12.0, 12.0), 1.6, 1.6);
        p.drawEllipse(QPointF(16.0, 12.0), 1.6, 1.6);
        break;
    }
    case SystemHub: {
        // Control center dual toggles (iOS/KDE control center style)
        p.drawRoundedRect(QRectF(3.5, 5.2, 17.0, 5.6), 2.8, 2.8);
        p.drawRoundedRect(QRectF(3.5, 13.2, 17.0, 5.6), 2.8, 2.8);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(17.5, 8.0), 1.8, 1.8);
        p.drawEllipse(QPointF(6.5, 16.0), 1.8, 1.8);
        break;
    }
    case WindowsHub: {
        // Overlapping desktop windows stack
        p.drawRoundedRect(QRectF(3.8, 7.2, 12.6, 11.4), 2.2, 2.2);
        path.moveTo(8.2, 7.2); path.lineTo(8.2, 5.4);
        path.quadTo(8.2, 4.2, 9.6, 4.2);
        path.lineTo(18.6, 4.2);
        path.quadTo(20.0, 4.2, 20.0, 5.6);
        path.lineTo(20.0, 14.0);
        path.quadTo(20.0, 15.2, 18.6, 15.2);
        path.lineTo(16.4, 15.2);
        break;
    }
    case ToolsHub: {
        // Minimalist touch toolspark / utility cross
        p.drawEllipse(QPointF(12, 12), 4.2, 4.2);
        path.moveTo(12, 3.4); path.lineTo(12, 6.2);
        path.moveTo(12, 17.8); path.lineTo(12, 20.6);
        path.moveTo(3.4, 12); path.lineTo(6.2, 12);
        path.moveTo(17.8, 12); path.lineTo(20.6, 12);
        path.moveTo(6.0, 6.0); path.lineTo(7.8, 7.8);
        path.moveTo(16.2, 16.2); path.lineTo(18.0, 18.0);
        path.moveTo(18.0, 6.0); path.lineTo(16.2, 7.8);
        path.moveTo(7.8, 16.2); path.lineTo(6.0, 18.0);
        break;
    }
    case Launcher: {
        // Classic 3x3 app-grid start menu icon
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                p.drawRoundedRect(QRectF(4.2 + col * 5.8, 4.2 + row * 5.8, 4.0, 4.0), 1.1, 1.1);
            }
        }
        break;
    }
    case Wifi: {
        p.drawArc(QRectF(3.0, 5.0, 18.0, 18.0), 45 * 16, 90 * 16);
        p.drawArc(QRectF(6.5, 8.5, 11.0, 11.0), 45 * 16, 90 * 16);
        p.drawArc(QRectF(9.5, 11.5, 5.0, 5.0), 45 * 16, 90 * 16);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(12.0, 18.2), 1.5, 1.5);
        break;
    }
    case Bluetooth: {
        path.moveTo(7.5, 7.5); path.lineTo(16.5, 16.0); path.lineTo(12.0, 20.0);
        path.lineTo(12.0, 4.0); path.lineTo(16.5, 8.0); path.lineTo(7.5, 16.5);
        break;
    }
    case Bell: {
        path.moveTo(6.0, 15.5);
        path.cubicTo(6.0, 10.5, 7.2, 5.5, 12.0, 5.5);
        path.cubicTo(16.8, 5.5, 18.0, 10.5, 18.0, 15.5);
        path.lineTo(19.5, 17.2); path.lineTo(4.5, 17.2); path.closeSubpath();
        path.moveTo(10.0, 19.5); path.quadTo(12.0, 21.0, 14.0, 19.5);
        break;
    }
    case Moon: {
        path.moveTo(18.5, 14.5);
        path.cubicTo(16.0, 15.2, 13.0, 14.2, 11.5, 12.0);
        path.cubicTo(10.0, 9.8, 10.2, 6.8, 12.0, 4.5);
        path.cubicTo(7.5, 4.8, 4.5, 8.6, 5.0, 13.2);
        path.cubicTo(5.6, 17.8, 9.8, 20.5, 14.5, 19.5);
        path.cubicTo(16.4, 19.1, 17.8, 17.0, 18.5, 14.5);
        break;
    }
    case Bolt: {
        path.moveTo(13.5, 3.5); path.lineTo(6.2, 13.0); path.lineTo(11.8, 13.0);
        path.lineTo(10.5, 20.5); path.lineTo(17.8, 11.0); path.lineTo(12.2, 11.0);
        path.closeSubpath();
        break;
    }
    case Lock: {
        p.drawRoundedRect(QRectF(5.5, 10.8, 13.0, 9.2), 2.2, 2.2);
        p.drawArc(QRectF(8.2, 4.5, 7.6, 9.0), 0, 180 * 16);
        path.moveTo(8.2, 9.0); path.lineTo(8.2, 10.8);
        path.moveTo(15.8, 9.0); path.lineTo(15.8, 10.8);
        break;
    }
    case Power: {
        p.drawArc(QRectF(5.0, 5.5, 14.0, 14.0), 128 * 16, 284 * 16);
        path.moveTo(12.0, 3.5); path.lineTo(12.0, 11.5);
        break;
    }
    case Proxy: {
        // Minimalist proxy routing diamond with dual traffic arcs/nodes
        path.moveTo(12.0, 3.2); path.lineTo(20.6, 12.0);
        path.lineTo(12.0, 20.8); path.lineTo(3.4, 12.0);
        path.closeSubpath();
        path.moveTo(7.4, 12.0); path.lineTo(16.6, 12.0);
        path.moveTo(12.0, 7.6); path.lineTo(12.0, 16.4);
        p.drawPath(path);
        path = QPainterPath();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(12.0, 12.0), 2.3, 2.3);
        break;
    }
    case Sun: {
        p.drawEllipse(QPointF(12.0, 12.0), 4.0, 4.0);
        for (int i = 0; i < 8; ++i) {
            const qreal a = i * M_PI / 4.0;
            path.moveTo(12.0 + qCos(a) * 6.4, 12.0 + qSin(a) * 6.4);
            path.lineTo(12.0 + qCos(a) * 8.9, 12.0 + qSin(a) * 8.9);
        }
        break;
    }
    case Music: {
        path.moveTo(9.5, 16.8); path.lineTo(9.5, 6.2); path.lineTo(18.5, 4.5); path.lineTo(18.5, 14.8);
        p.drawPath(path);
        path = QPainterPath();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(7.3, 17.0), 2.5, 2.0);
        p.drawEllipse(QPointF(16.3, 15.0), 2.5, 2.0);
        break;
    }
    case MediaPrev: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(5.0, 6.0, 2.4, 12.0), 1.0, 1.0);
        QPolygonF tri;
        tri << QPointF(18.2, 6.0) << QPointF(18.2, 18.0) << QPointF(8.6, 12.0);
        p.drawPolygon(tri);
        break;
    }
    case MediaPlay: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPolygonF tri;
        tri << QPointF(7.5, 5.4) << QPointF(7.5, 18.6) << QPointF(19.0, 12.0);
        p.drawPolygon(tri);
        break;
    }
    case MediaPause: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(6.5, 5.5, 3.8, 13.0), 1.4, 1.4);
        p.drawRoundedRect(QRectF(13.7, 5.5, 3.8, 13.0), 1.4, 1.4);
        break;
    }
    case MediaNext: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPolygonF tri;
        tri << QPointF(5.8, 6.0) << QPointF(5.8, 18.0) << QPointF(15.4, 12.0);
        p.drawPolygon(tri);
        p.drawRoundedRect(QRectF(16.6, 6.0, 2.4, 12.0), 1.0, 1.0);
        break;
    }
    case ChevronRight: {
        path.moveTo(9.2, 6.0); path.lineTo(15.2, 12.0); path.lineTo(9.2, 18.0);
        break;
    }
    case ChevronLeft: {
        path.moveTo(14.8, 6.0); path.lineTo(8.8, 12.0); path.lineTo(14.8, 18.0);
        break;
    }
    case Hotspot: {
        // Apple Personal Hotspot twin interlocking rings
        p.drawEllipse(QPointF(9.0, 12.0), 5.0, 5.0);
        p.drawEllipse(QPointF(15.0, 12.0), 5.0, 5.0);
        break;
    }
    case Cellular: {
        // 4 ascending cellular signal bars (iOS/macOS style)
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(4.0, 15.2, 2.8, 4.8), 1.0, 1.0);
        p.drawRoundedRect(QRectF(8.4, 12.0, 2.8, 8.0), 1.0, 1.0);
        p.drawRoundedRect(QRectF(12.8, 8.6, 2.8, 11.4), 1.0, 1.0);
        p.drawRoundedRect(QRectF(17.2, 5.0, 2.8, 15.0), 1.0, 1.0);
        break;
    }
    default: break;
    }
}
} // namespace FloatingIcons::Detail
