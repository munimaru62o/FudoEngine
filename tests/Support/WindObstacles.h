// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/wind/Wind.h"
#include "fudo/wind/WindObstacle.h"

namespace fudo::tests
{
/**
 * Makes a box of cells of the wind as solid as share, for the tests of the wind alone.
 * Each face is as open as the fuller of the two cells on its sides leaves it, like a solid thing thicker than a cell,
 * so the faces of the cells next to the box toward it are set too.
 * The box must be in the wind (the cells next to it may be outside).
 */
inline void SetSolidBox(wind::Wind& wind, const core::CellBox& box, float share)
{
    // The solid share of a cell after the change, or nullptr if it is outside the wind
    const auto findSolidShare = [&](const core::CellCoord& cell) -> const float* {
        const float* current = wind.TryGetSolidShare(cell);
        return current != nullptr && core::IsInBox(box, cell) ? &share : current;
    };
    // The box and the cells before it along each axis, the ones in the wind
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
    std::vector<wind::WindObstacle> obstacles;
    core::ForEachCellInBox(changed, [&](const core::CellCoord& cell) {
        const float* solidShare = findSolidShare(cell);
        REQUIRE(solidShare != nullptr);
        wind::WindObstacle obstacle{ *solidShare };
        for (int32_t axis = 0; axis < core::CellCoord::AxisCount; ++axis)
        {
            core::CellCoord next = cell;
            ++next[axis];
            const float* nextSolidShare = findSolidShare(next);
            obstacle.NextOpenShares[axis] = 1.0f - std::max(*solidShare, nextSolidShare != nullptr ? *nextSolidShare : *solidShare);
        }
        obstacles.push_back(obstacle);
    });
    REQUIRE(wind.SetObstacles(changed, obstacles).IsSuccess());
}
} // namespace fudo::tests
