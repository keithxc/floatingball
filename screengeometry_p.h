#pragma once

#include "floatingball.h"
#include <QPair>
#include <QRect>
#include <algorithm>
#include <limits>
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
    const int minimum = qMin(FloatingBall::kMinDiameter, limit);
    const qreal value = preferred * scale;
    // Clamp before rounding: converting an out-of-range real to int is undefined.
    if (!(value > minimum)) return minimum; // Also gives NaN a stable fallback.
    if (value >= limit) return limit;
    return qRound(value);
}

inline QPoint clamp(const QPoint &pos, const QSize &size, const QRect &bounds)
{
    const auto axis = [](int pos, int start, int length, int extent) {
        const qint64 end = std::min<qint64>(std::numeric_limits<int>::max(),
            qint64(start) + std::max<qint64>(0, qint64(length) - std::max(0, extent)));
        return int(std::clamp<qint64>(pos, start, end));
    };
    return {axis(pos.x(), bounds.x(), bounds.width(), size.width()),
            axis(pos.y(), bounds.y(), bounds.height(), size.height())};
}

// Keep the usual edge padding where space permits, without inverted intervals
// or pushing a ball outside very small/transient work areas.
inline QPair<int, int> span(int start, int length, int extent, int padding = 8)
{
    const qint64 room = std::max<qint64>(0, qint64(length) - std::max(0, extent));
    const qint64 inset = std::min<qint64>(std::max(0, padding), room / 2);
    const auto coordinate = [](qint64 value) {
        return int(std::clamp<qint64>(value, std::numeric_limits<int>::min(),
                                    std::numeric_limits<int>::max()));
    };
    return {coordinate(qint64(start) + inset), coordinate(qint64(start) + room - inset)};
}
}
