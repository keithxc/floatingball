#pragma once

#include "floatingball.h"
#include <QPair>
#include <QRect>
#include <QPair>
#include <QtMath>

// Qt window, screen and event geometries are already device-independent pixels.
// DPR belongs to the backing store; multiplying these coordinates by it breaks
// mixed-DPI desktops, whose screen origins can also leave virtual desktop gaps.
namespace ScreenGeometry {
inline qreal scale(const QSize &logicalSize)
{
    return qBound(0.6, qMin(logicalSize.width() / 1280.0, logicalSize.height() / 800.0), 1.0);
}

inline int diameter(qreal preferred, qreal scale, const QRect &bounds)
{
    const int limit = qMax(1, qMin(bounds.width(), bounds.height()));
    return qBound(qMin(FloatingBall::kMinDiameter, limit), qRound(preferred * scale), limit);
}

inline QPoint clamp(const QPoint &pos, const QSize &size, const QRect &bounds)
{
    return {qBound(bounds.left(), pos.x(), qMax(bounds.left(), bounds.right() - size.width() + 1)),
            qBound(bounds.top(), pos.y(), qMax(bounds.top(), bounds.bottom() - size.height() + 1))};
}

// Keep the usual edge padding where space permits, without inverted intervals
// or pushing a ball outside very small/transient work areas.
inline QPair<int, int> span(int start, int length, int extent, int padding = 8)
{
    const int room = qMax(0, length - extent);
    const int inset = qMin(padding, room / 2);
    return {start + inset, start + room - inset};
}
}
