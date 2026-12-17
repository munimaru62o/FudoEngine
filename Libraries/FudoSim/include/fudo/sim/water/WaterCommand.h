// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/space/Coord.h"

namespace fudo::sim
{
/**
 * @struct AddWaterCommand
 * @brief Adds water to the column that contains a position, e.g. for a spring or rain.
 *
 * @note The height of the position is not used: a column has only one body of water, on top of its ground.
 */
struct AddWaterCommand
{
    core::WorldPos Position;

    /** The amount of water (m^3). More than 0. */
    float Volume = 0.0f;
};
} // namespace fudo::sim
