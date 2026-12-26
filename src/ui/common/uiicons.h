#pragma once

#include "uiicons_draw.h"

namespace FloatingIcons {
inline QIcon make(Icon icon, const QColor &color = QColor("#dce3ed"), int logicalSize = 20)
{
    // At 2x DPR the largest allocation is 4 MiB.
    if (logicalSize < 1 || logicalSize > 512) return {};
    QPixmap pixmap(logicalSize * 2, logicalSize * 2);
    if (pixmap.isNull()) return {};
    pixmap.setDevicePixelRatio(2);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    const qreal inset = logicalSize >= 12 ? 0.5 : 0.0;
    draw(p, icon, QRectF(inset, inset, logicalSize - inset * 2.0, logicalSize - inset * 2.0), color);
    return QIcon(pixmap);
}

} // namespace FloatingIcons
