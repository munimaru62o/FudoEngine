// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <cstdint>

#include "fudo/water/WaterVelocity.h"

namespace fudo::water
{
// A column has one layer of water for each open space in it, e.g. one on a bridge and one under it.
// The top layer is the one on the ground height of the column. It is open to the sky.

/**
 * The ground heights, and the floors and ceilings of the lower layers, are from -MaxWaterGroundHeight to MaxWaterGroundHeight (m).
 * Far beyond any real use, and far below the largest float, so nothing overflows in the calculation,
 * not even in a difference or a product of the values.
 */
inline constexpr float MaxWaterGroundHeight = 1.0e6f;

/**
 * @struct LowerWaterLayer
 * @brief The space for a layer of water under the ground height of a column, e.g. under a bridge or in a tunnel.
 */
struct LowerWaterLayer
{
    friend bool operator==(const LowerWaterLayer&, const LowerWaterLayer&) = default;

    /** The column in its chunk, as LocalToIndex gives it. */
    int32_t ColumnIndex = 0;

    /** The height that the water stands on (m). */
    float Floor = 0.0f;

    /** The bottom of what is over the water (m). Above Floor. */
    float Ceiling = 0.0f;
};

/**
 * @struct WaterLayer
 * @brief The water in one layer of a column, as Water::ForEachLayer gives it.
 */
struct WaterLayer
{
    /** The height that the water stands on (m). */
    float Floor = 0.0f;

    /** The bottom of what is over the water (m). Infinity for the top layer. */
    float Ceiling = 0.0f;

    /**
     * The depth of the water (m). More than the height of the layer if the water is under pressure:
     * Floor + Depth is the level that the water would rise to if the layer were open to the sky.
     */
    float Depth = 0.0f;

    WaterVelocity Velocity;
};

/**
 * Whether there is any water at a depth, however little.
 * Leaving out what is not wet changes no result, unlike with a limit such as FullyWetDepth or MinWaterVelocityDepth.
 */
[[nodiscard]] inline bool IsWet(float depth)
{
    return depth > 0.0f;
}

/** How high the water stands above the floor of its layer (m): its depth, but at most up to the ceiling when it is under pressure. */
[[nodiscard]] inline float GetFilledHeight(const WaterLayer& layer)
{
    return std::min(layer.Depth, layer.Ceiling - layer.Floor);
}
} // namespace fudo::water
