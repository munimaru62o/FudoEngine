// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>

#include "fudo/sim/water/Water.h"

namespace fudo::sim::water
{
/**
 * The part of the weights that the wet columns need for the water level to come only from them.
 * The column a position is in always has at least a quarter of the weight (its center is the nearest one),
 * so the level at a position in a fully wet column always comes only from wet columns.
 */
inline constexpr float WetLevelShare = 0.25f;

/**
 * @struct ColumnWater
 * @brief The water of one column, to blend with BlendColumns.
 */
struct ColumnWater
{
    /** m. */
    float GroundHeight = 0.0f;

    /** m. */
    float Depth = 0.0f;

    WaterVelocity Velocity;
};

/** How wet a column is, from 0 (dry) to 1 (FullyWetDepth or deeper). */
[[nodiscard]] inline float GetWetness(float depth)
{
    return std::clamp(depth / FullyWetDepth, 0.0f, 1.0f);
}

/**
 * The water at a position, blended from the four columns whose centers are around it.
 *
 * - The depth and the velocity are blended from the columns by how near their centers are (bilinear),
 *   so they fall to 0 toward dry columns.
 * - The level is blended only from the wet columns, weighted also by how wet they are,
 *   so it stays flat up to the shore instead of rising toward the ground of a dry column (e.g. a cliff next to the water).
 *   While the wet columns have less than WetLevelShare of the weights, it is blended toward the levels of all the columns,
 *   which it reaches when none is wet. Every weight changes smoothly, so the level does not jump.
 * - A column that does not exist (the edge of the water) has no weight, and the others are blended without it.
 *
 * @param columns The four columns, at (x, y), (x + 1, y), (x, y + 1) and (x + 1, y + 1). std::nullopt where a column does not exist.
 * @param fractionX Where the position is between the centers of the columns along X, from 0 (at x) to 1 (at x + 1).
 * @param fractionY The same along Y.
 * @return std::nullopt if no column with weight exists. The column the position is in always has weight.
 */
[[nodiscard]] inline std::optional<WaterSurface> BlendColumns(
    const std::array<std::optional<ColumnWater>, 4>& columns, float fractionX, float fractionY)
{
    const std::array<float, 4> nearnesses = {
        (1.0f - fractionX) * (1.0f - fractionY),
        fractionX * (1.0f - fractionY),
        (1.0f - fractionX) * fractionY,
        fractionX * fractionY,
    };
    float totalWeight = 0.0f;
    float depths = 0.0f;
    float velocitiesX = 0.0f;
    float velocitiesY = 0.0f;
    float levels = 0.0f;
    float wetWeight = 0.0f;
    float wetLevels = 0.0f;
    for (std::size_t i = 0; i < columns.size(); ++i)
    {
        if (!columns[i].has_value())
        {
            continue;
        }
        const ColumnWater& column = *columns[i];
        const float weight = nearnesses[i];
        const float level = column.GroundHeight + column.Depth;
        totalWeight += weight;
        depths += weight * column.Depth;
        velocitiesX += weight * column.Velocity.X;
        velocitiesY += weight * column.Velocity.Y;
        levels += weight * level;
        const float wetness = weight * GetWetness(column.Depth);
        wetWeight += wetness;
        wetLevels += wetness * level;
    }
    if (totalWeight <= 0.0f)
    {
        return std::nullopt;
    }
    // The levels of all the columns count for the part of WetLevelShare that the wet columns do not reach
    const float allLevelsWeight = std::max(WetLevelShare * totalWeight - wetWeight, 0.0f) / totalWeight;
    return WaterSurface{
        (wetLevels + allLevelsWeight * levels) / (wetWeight + allLevelsWeight * totalWeight),
        depths / totalWeight,
        WaterVelocity{ velocitiesX / totalWeight, velocitiesY / totalWeight },
    };
}
} // namespace fudo::sim::water
