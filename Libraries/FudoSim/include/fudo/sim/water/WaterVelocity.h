// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/space/Coord.h"

namespace fudo::sim
{
/** The tag of WaterVelocity. Never defined; only a name. */
struct WaterVelocityTag;

/**
 * How fast the water in a column moves (m/s), along X and Y.
 *
 * In its own file like WindVelocity, so code that only converts it (e.g. to the units of a host engine) does not need all of Water.h.
 */
using WaterVelocity = core::Vec2<WaterVelocityTag, float>;
} // namespace fudo::sim
