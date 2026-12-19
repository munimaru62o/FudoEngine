// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "fudo/core/base/Result.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindVelocity.h"

// How long a step of the wind takes, in a region the size of a small level.
// Hidden, since it takes a while and only means something in an optimized build. Run it with:
//   FudoTests "[benchmark]" --benchmark-samples 10

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::GridSpace;
using fudo::core::Result;
using fudo::sim::Wind;
using fudo::sim::WindDesc;
using fudo::sim::WindVelocity;

namespace
{
/** 2 m cells, 8 per chunk side, 40 pressure iterations, 5 m/s along X: the settings of a small level. */
constexpr WindDesc LevelDesc{ GridSpace{ 2.0, 3 }, 1.0 / 30.0, 40, WindVelocity{ 5.0f, 0.0f, 0.0f } };

// The region: 4 x 4 x 3 chunks (64 m x 64 m x 48 m, 24576 cells)

constexpr int32_t RegionFirstXY = -2;
constexpr int32_t RegionLastXY = 1;
constexpr int32_t RegionFirstZ = -1;
constexpr int32_t RegionLastZ = 1;
} // namespace

TEST_CASE("A step of the wind in a region the size of a small level", "[.][benchmark][sim][wind]")
{
    Result<Wind> created = Wind::Create(LevelDesc);
    REQUIRE(created.HasValue());
    Wind wind = std::move(*created);
    for (int32_t z = RegionFirstZ; z <= RegionLastZ; ++z)
    {
        for (int32_t y = RegionFirstXY; y <= RegionLastXY; ++y)
        {
            for (int32_t x = RegionFirstXY; x <= RegionLastXY; ++x)
            {
                REQUIRE(wind.CreateChunk(ChunkCoord{ x, y, z }).IsSuccess());
            }
        }
    }

    // Solid ground below Z 0, and a wall 1 cell thick, 8 cells wide and 3 cells high across the wind
    const int32_t chunkSize = fudo::core::GetChunkSizeInCells(LevelDesc.Space);
    const CellBox ground{
        CellCoord{ RegionFirstXY * chunkSize, RegionFirstXY * chunkSize, RegionFirstZ * chunkSize },
        CellCoord{ (RegionLastXY + 1) * chunkSize - 1, (RegionLastXY + 1) * chunkSize - 1, -1 },
    };
    const CellBox wall{ CellCoord{ 4, -4, 0 }, CellCoord{ 4, 3, 2 } };
    for (const CellBox& box : { ground, wall })
    {
        const std::size_t count = static_cast<std::size_t>(box.Max.X - box.Min.X + 1)
            * static_cast<std::size_t>(box.Max.Y - box.Min.Y + 1)
            * static_cast<std::size_t>(box.Max.Z - box.Min.Z + 1);
        const std::vector<float> shares(count, 1.0f);
        REQUIRE(wind.SetSolidShares(box, shares).IsSuccess());
    }
    // Past the first steps, while the wind settles around the wall
    for (int32_t i = 0; i < 10; ++i)
    {
        wind.Step();
    }

    BENCHMARK("Step")
    {
        wind.Step();
    };
}
