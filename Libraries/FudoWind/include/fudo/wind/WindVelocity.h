// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/space/Coord.h"

namespace fudo::wind
{
/** The tag of WindVelocity. Never defined; only a name. */
struct WindVelocityTag;

/** How fast the air moves (m/s), along X, Y and Z. */
using WindVelocity = core::Vec3<WindVelocityTag, float>;

/**
 * The fastest wind that can be given to the wind, along each axis (m/s). Far beyond any real wind,
 * and far below the largest float, so nothing overflows in the calculation.
 */
inline constexpr float MaxWindSpeed = 1000.0f;
} // namespace fudo::wind
