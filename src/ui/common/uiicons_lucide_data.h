#pragma once
// Canonical 24x24 vector icon geometry for FloatingBall.
// Source icons: Lucide Icons (https://lucide.dev), licensed under the ISC License.
// Copyright (c) 2026 Lucide Icons and Contributors (ISC).
// Portions derived from Feather Icons: Copyright (c) 2013-present Cole Bemis (MIT).

#include "uiicons_types.h"
#include <cstdint>

namespace FloatingIcons {

enum class PathOp : uint8_t {
    MoveTo  = 0, // 2 coords: x, y
    LineTo  = 1, // 2 coords: x, y
    CubicTo = 2, // 6 coords: x1, y1, x2, y2, x, y
    Close   = 3  // 0 coords
};

struct VectorIconData {
    const uint8_t *ops;    // PathOp bytecodes
    uint16_t opCount;
    const int16_t *coords; // Fixed-point 1/256 units in 24x24 viewBox
    uint16_t coordCount;
};

VectorIconData lucideIconData(Icon icon) noexcept;

} // namespace FloatingIcons
