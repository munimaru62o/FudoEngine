// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <limits>

#include "fudo/core/space/ColumnSpace.h"
#include "fudo/sim/water/WaterVelocity.h"

namespace fudo::sim
{
/**
 * How many columns around its chunk a surface from Water::ForEachLowerSurface has on each side.
 * A mesh drawn for the chunk goes 2 columns past it, into the walls,
 * and FudoWater.ush reads up to 2 columns away from a vertex.
 */
inline constexpr int32_t LowerSurfaceBorder = 4;

/** The number of columns along one side of a surface from Water::ForEachLowerSurface. */
[[nodiscard]] inline int32_t GetLowerSurfaceSize(const core::ColumnSpace& space)
{
    return core::GetChunkSizeInCells(space) + 2 * LowerSurfaceBorder;
}

/**
 * How many columns of the open water in front of an entrance the lower surface draws, instead of the surface of the top layer.
 * The two meet there, where both have the same values. At the entrance itself, the surface of the top layer would fade out toward the dry deck.
 *
 * 3 is the least that keeps the deck out of the surface of the top layer:
 * a triangle over the place where they meet has a vertex in the first of these columns, and FudoWater.ush reads 2 columns further from there.
 */
inline constexpr int32_t LowerSurfaceOpenColumns = 3;

/**
 * @struct SurfaceHeights
 * @brief A range of heights in a column (m), e.g. where a surface draws the water. Floor is above Ceiling if there are none.
 */
struct SurfaceHeights
{
    float Floor = std::numeric_limits<float>::infinity();
    float Ceiling = -std::numeric_limits<float>::infinity();
};

/**
 * @struct LowerSurfaceColumn
 * @brief One column of a water surface under the top layer, as Water::ForEachLowerSurface gives it.
 */
struct LowerSurfaceColumn
{
    /**
     * The height of the water surface (m), at most up to the ceiling. The floor where it is dry.
     * In a wall, about the level of the columns next to it, so the surface goes on flat into the wall.
     * Behind a thin wall, that can be in another space, e.g. a cave. OtherHeights keeps the surface from being drawn there.
     */
    float Level = 0.0f;

    /** The depth of the water (m), at most up to the ceiling. 0 in a wall. */
    float Depth = 0.0f;

    WaterVelocity Velocity;

    /** Where this surface must not be drawn. Without it, two surfaces would cover each other where they meet, e.g. at an entrance. */
    SurfaceHeights OtherHeights;

    /**
     * The heights of the places in the column that get their water from this surface, e.g. particles that float on it.
     * They go on from the layer halfway into the ground to the layers over and under it,
     * so a place a little above the ceiling or below the floor still belongs to it.
     * In a wall, they go on from the level instead, also only halfway to the levels of other surfaces in the wall.
     * No place belongs to two surfaces, except right at the height where they are divided.
     * There are none where the column is only here for the ones next to it, and another surface or the top layer has the places.
     */
    SurfaceHeights OwnHeights;
};
} // namespace fudo::sim
