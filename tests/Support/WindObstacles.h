// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindObstacle.h"

namespace fudo::tests
{
/**
 * Makes a box of cells of the wind as solid as share, for the tests of the wind alone.
 * Each face is as open as the fuller of the two cells on its sides leaves it, like a solid thing thicker than a cell,
 * so the faces of the cells next to the box toward it are set too.
 * The cells must be in chunks of the wind (the cells next to the box may be in none).
 */
inline void SetSolidBox(sim::Wind& wind, const core::CellBox& box, float share)
{
    const auto isInBox = [&](const core::CellCoord& cell) {
        return cell.X >= box.Min.X && cell.X <= box.Max.X && cell.Y >= box.Min.Y && cell.Y <= box.Max.Y && cell.Z >= box.Min.Z && cell.Z <= box.Max.Z;
    };
    // The solid share of a cell after the change, or nullptr if it is in no chunk
    const auto findSolidShare = [&](const core::CellCoord& cell) -> const float* {
        const float* current = wind.TryGetSolidShare(cell);
        return current != nullptr && isInBox(cell) ? &share : current;
    };
    // The box and the cells before it along each axis, the ones in chunks
    core::CellBox changed = box;
    for (int32_t axis = 0; axis < core::CellCoord::AxisCount; ++axis)
    {
        core::CellCoord before = box.Min;
        --before[axis];
        if (wind.TryGetSolidShare(before) != nullptr)
        {
            changed.Min[axis] = before[axis];
        }
    }
    std::vector<sim::WindObstacle> obstacles;
    for (int32_t z = changed.Min.Z; z <= changed.Max.Z; ++z)
    {
        for (int32_t y = changed.Min.Y; y <= changed.Max.Y; ++y)
        {
            for (int32_t x = changed.Min.X; x <= changed.Max.X; ++x)
            {
                const core::CellCoord cell{ x, y, z };
                const float* solidShare = findSolidShare(cell);
                REQUIRE(solidShare != nullptr);
                sim::WindObstacle obstacle{ *solidShare };
                for (int32_t axis = 0; axis < core::CellCoord::AxisCount; ++axis)
                {
                    core::CellCoord next = cell;
                    ++next[axis];
                    const float* nextSolidShare = findSolidShare(next);
                    obstacle.NextOpenShares[axis] = 1.0f - std::max(*solidShare, nextSolidShare != nullptr ? *nextSolidShare : *solidShare);
                }
                obstacles.push_back(obstacle);
            }
        }
    }
    REQUIRE(wind.SetObstacles(changed, obstacles).IsSuccess());
}
} // namespace fudo::tests
