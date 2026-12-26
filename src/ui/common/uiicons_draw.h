#pragma once

#include "uiicons_lucide_data.h"
#include <algorithm>

namespace FloatingIcons {
inline void draw(QPainter &p, Icon icon, const QRectF &rect, const QColor &color, qreal stroke24 = 0.0)
{
    if (rect.isEmpty()) return;
    const VectorIconData data = lucideIconData(icon);
    if (!data.ops || data.opCount == 0) return;

    const qreal side = std::min(rect.width(), rect.height());
    if (side <= 0.0) return;

    QPainterPath path;
    uint16_t ci = 0;
    constexpr qreal kInv = 1.0 / 256.0;
    for (uint16_t i = 0; i < data.opCount; ++i) {
        switch (static_cast<PathOp>(data.ops[i])) {
        case PathOp::MoveTo:
            path.moveTo(data.coords[ci] * kInv, data.coords[ci + 1] * kInv);
            ci += 2;
            break;
        case PathOp::LineTo:
            path.lineTo(data.coords[ci] * kInv, data.coords[ci + 1] * kInv);
            ci += 2;
            break;
        case PathOp::CubicTo:
            path.cubicTo(data.coords[ci] * kInv, data.coords[ci + 1] * kInv,
                         data.coords[ci + 2] * kInv, data.coords[ci + 3] * kInv,
                         data.coords[ci + 4] * kInv, data.coords[ci + 5] * kInv);
            ci += 6;
            break;
        case PathOp::Close:
            path.closeSubpath();
            break;
        }
    }

    const qreal effectiveStroke = stroke24 > 0.0 ? stroke24 : (side <= 16.5 ? 1.9 : 1.75);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.translate(rect.center().x() - side * 0.5, rect.center().y() - side * 0.5);
    p.scale(side / 24.0, side / 24.0);
    p.setPen(QPen(color, effectiveStroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    if (icon == Record) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#ff5c77"));
        p.drawEllipse(QPointF(12.0, 12.0), 3.2, 3.2);
    }
    p.restore();
}

} // namespace FloatingIcons
