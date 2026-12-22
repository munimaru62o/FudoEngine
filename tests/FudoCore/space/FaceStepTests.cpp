// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/FaceStep.h"

using fudo::core::AxisX;
using fudo::core::AxisY;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ColumnCoord;
using fudo::core::FaceStep;
using fudo::core::FaceSteps;
using fudo::core::TryStep;

TEST_CASE("FaceSteps gives the six neighbors that share a face", "[core][face-step]")
{
    std::vector<CellCoord> neighbors;
    for (const FaceStep& step : FaceSteps)
    {
        const std::optional<CellCoord> neighbor = TryStep(CellCoord{ 10, -20, 0 }, step);
        REQUIRE(neighbor.has_value());
        neighbors.push_back(*neighbor);
    }

    CHECK(neighbors
        == std::vector<CellCoord>{
            CellCoord{ 11, -20, 0 },
            CellCoord{ 9, -20, 0 },
            CellCoord{ 10, -19, 0 },
            CellCoord{ 10, -21, 0 },
            CellCoord{ 10, -20, 1 },
            CellCoord{ 10, -20, -1 },
        });
}

TEST_CASE("TryStep steps between columns too", "[core][face-step]")
{
    CHECK(TryStep(ColumnCoord{ 3, 4 }, FaceStep{ AxisX, -1 }) == ColumnCoord{ 2, 4 });
    CHECK(TryStep(ColumnCoord{ 3, 4 }, FaceStep{ AxisY, 1 }) == ColumnCoord{ 3, 5 });
    CHECK_FALSE(TryStep(ColumnCoord{ 0, std::numeric_limits<int32_t>::max() }, FaceStep{ AxisY, 1 }).has_value());
}

TEST_CASE("TryStep gives nothing past the ends of the coordinates", "[core][face-step]")
{
    constexpr int32_t Min = std::numeric_limits<int32_t>::min();
    constexpr int32_t Max = std::numeric_limits<int32_t>::max();

    for (int32_t axis = 0; axis < ChunkCoord::AxisCount; ++axis)
    {
        CAPTURE(axis);
        ChunkCoord first;
        first[axis] = Min;
        ChunkCoord last;
        last[axis] = Max;

        CHECK_FALSE(TryStep(first, FaceStep{ axis, -1 }).has_value());
        CHECK_FALSE(TryStep(last, FaceStep{ axis, 1 }).has_value());

        // The other way, and along the other axes, there is a neighbor
        const std::optional<ChunkCoord> second = TryStep(first, FaceStep{ axis, 1 });
        REQUIRE(second.has_value());
        CHECK((*second)[axis] == Min + 1);
        CHECK(TryStep(last, FaceStep{ (axis + 1) % ChunkCoord::AxisCount, 1 }).has_value());
    }
}
