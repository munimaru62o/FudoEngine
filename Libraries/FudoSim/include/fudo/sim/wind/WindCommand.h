// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/sim/wind/WindVelocity.h"

namespace fudo::sim
{
/**
 * @struct SetAmbientWindCommand
 * @brief Changes the ambient wind, e.g. when the weather changes.
 *
 * The edges of the wind take it at the next step, and it blows in from there.
 */
struct SetAmbientWindCommand
{
    /** Each component within MaxWindSpeed. */
    WindVelocity Wind;
};
} // namespace fudo::sim
