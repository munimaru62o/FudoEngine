// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/sim/water/WaterVelocity.h"

namespace fudo::sim
{
/**
 * A column this deep or deeper counts fully as wet near the shore (m).
 * Shallower columns count less, down to not at all when dry, so the shore does not jump when a column becomes wet or dry.
 * Used for the level of Water::FindSurface, and meant for drawing the shore too (e.g. given to materials),
 * so both count a column as wet from the same depth. How they find the level near the shore can still differ.
 */
inline constexpr float FullyWetDepth = 0.005f;

/**
 * @struct WaterSurface
 * @brief The water at a position, from Water::FindSurface.
 */
struct WaterSurface
{
    /**
     * The height of the water surface (m). Over dry ground near wet columns, the level of those columns.
     * Toward the center of a dry column, it goes to the height of its ground (see Water::FindSurface).
     * Above the ceiling where the water is under pressure (see WaterLayer::Depth).
     */
    float Level = 0.0f;

    /** m. */
    float Depth = 0.0f;

    WaterVelocity Velocity;
};
} // namespace fudo::sim
