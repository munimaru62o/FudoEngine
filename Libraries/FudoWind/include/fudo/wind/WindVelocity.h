// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/space/Coord.h"

namespace fudo::wind
{
/** The tag of WindVelocity. Never defined; only a name. */
struct WindVelocityTag;

/**
 * How fast the air moves (m/s), along X, Y and Z.
 *
 * In its own file, since both Wind.h and WindCommand.h use it, and Wind.h includes WindCommand.h.
 */
using WindVelocity = core::Vec3<WindVelocityTag, float>;
} // namespace fudo::wind
