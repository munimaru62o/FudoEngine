// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindCommand.h"
#include "fudo/sim/wind/WindVelocity.h"

using Catch::Approx;
using fudo::core::ChunkCoord;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::Result;
using fudo::core::WorldPos;
using fudo::sim::MaxPressureIterations;
using fudo::sim::MaxWindCellSize;
using fudo::sim::MaxWindSpeed;
using fudo::sim::MinWindCellSize;
using fudo::sim::SetAmbientWindCommand;
using fudo::sim::Wind;
using fudo::sim::WindDesc;
using fudo::sim::WindVelocity;

namespace
{
constexpr double StepSeconds = 1.0 / 30.0;

/** 1 m cells, 4 per chunk side, no wind. */
constexpr WindDesc ValidDesc{ GridSpace{ 1.0, 2 }, StepSeconds, 50, WindVelocity{} };

/** The test region: chunks from -1 to 1 on each axis, 12 cells across. */
constexpr int32_t RegionFirst = -1;
constexpr int32_t RegionLast = 1;

/** The rounding errors of the float velocities (m/s). */
constexpr float SpeedTolerance = 1e-4f;

Wind MakeWind(const WindDesc& desc)
{
    Result<Wind> wind = Wind::Create(desc);
    REQUIRE(wind.HasValue());
    return std::move(*wind);
}

/** Creates the chunks of the test region, along X first, or along Z first if reversed. */
void CreateRegion(Wind& wind, bool reversed = false)
{
    for (int32_t a = RegionFirst; a <= RegionLast; ++a)
    {
        for (int32_t b = RegionFirst; b <= RegionLast; ++b)
        {
            for (int32_t c = RegionFirst; c <= RegionLast; ++c)
            {
                const ChunkCoord chunk = reversed ? ChunkCoord{ a, b, c } : ChunkCoord{ c, b, a };
                REQUIRE(wind.CreateChunk(chunk).HasValue());
            }
        }
    }
}

/** The wind at the center of each cell of the chunk. */
std::vector<WindVelocity> GetChunkVelocities(const Wind& wind, const ChunkCoord& chunk)
{
    std::vector<WindVelocity> velocities(static_cast<std::size_t>(fudo::core::GetCellsPerChunk(wind.GetSpace())));
    for (int32_t i = 0; i < wind.GetChunkCount(); ++i)
    {
        if (wind.GetChunkCoord(i) == chunk)
        {
            wind.GetVelocities(i, velocities);
            return velocities;
        }
    }
    FAIL("the chunk does not exist");
    return velocities;
}

void CheckVelocity(const WindVelocity& actual, const WindVelocity& expected, float tolerance)
{
    CHECK(actual.X == Approx(expected.X).margin(tolerance));
    CHECK(actual.Y == Approx(expected.Y).margin(tolerance));
    CHECK(actual.Z == Approx(expected.Z).margin(tolerance));
}
} // namespace

TEST_CASE("Validate accepts a valid WindDesc and rejects broken values", "[sim][wind]")
{
    CHECK(Validate(ValidDesc).HasValue());

    WindDesc desc = ValidDesc;
    SECTION("an invalid space")
    {
        desc.Space.CellSize = 0.3;
    }
    SECTION("a cell too large for the float calculation")
    {
        desc.Space.CellSize = MaxWindCellSize * 2.0;
    }
    SECTION("a cell too small for the float calculation")
    {
        desc.Space.CellSize = MinWindCellSize / 2.0;
    }
    SECTION("a step that is not more than 0")
    {
        desc.StepSeconds = 0.0;
    }
    SECTION("a step that is NaN")
    {
        desc.StepSeconds = std::numeric_limits<double>::quiet_NaN();
    }
    SECTION("no pressure iterations")
    {
        desc.PressureIterations = 0;
    }
    SECTION("too many pressure iterations")
    {
        desc.PressureIterations = MaxPressureIterations + 1;
    }
    SECTION("an ambient wind faster than MaxWindSpeed")
    {
        desc.AmbientWind.Y = -MaxWindSpeed * 2.0f;
    }
    SECTION("an ambient wind that is NaN")
    {
        desc.AmbientWind.Z = std::numeric_limits<float>::quiet_NaN();
    }
    const fudo::core::ValidationResult result = Validate(desc);
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    CHECK(Wind::Create(desc).HasError());
}

TEST_CASE("CreateChunk rejects a chunk that exists or is outside the range of cell coordinates", "[sim][wind]")
{
    Wind wind = MakeWind(ValidDesc);
    REQUIRE(wind.CreateChunk(ChunkCoord{ 0, 0, 0 }).HasValue());

    const fudo::core::ValidationResult again = wind.CreateChunk(ChunkCoord{ 0, 0, 0 });
    REQUIRE(again.HasError());
    CHECK(again.GetError().Code == ErrorCode::AlreadyExists);

    const fudo::core::ValidationResult outside = wind.CreateChunk(ChunkCoord{ std::numeric_limits<int32_t>::max(), 0, 0 });
    REQUIRE(outside.HasError());
    CHECK(outside.GetError().Code == ErrorCode::OutOfRange);
    CHECK(wind.GetChunkCount() == 1);
}

TEST_CASE("Enqueue rejects an ambient wind that is not within MaxWindSpeed", "[sim][wind]")
{
    Wind wind = MakeWind(ValidDesc);
    const fudo::core::ValidationResult tooFast = wind.Enqueue(SetAmbientWindCommand{ WindVelocity{ MaxWindSpeed * 2.0f, 0.0f, 0.0f } });
    REQUIRE(tooFast.HasError());
    CHECK(tooFast.GetError().Code == ErrorCode::InvalidArgument);
    CHECK(wind.Enqueue(SetAmbientWindCommand{ WindVelocity{ 0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f } }).HasError());

    // Nothing was queued
    wind.Step();
    CHECK(wind.GetAmbientWind() == WindVelocity{});
}

TEST_CASE("A steady ambient wind stays the same everywhere", "[sim][wind]")
{
    const WindVelocity ambient{ 3.0f, -1.0f, 0.5f };
    WindDesc desc = ValidDesc;
    desc.AmbientWind = ambient;
    Wind wind = MakeWind(desc);
    CreateRegion(wind);

    constexpr int32_t StepCount = 20;
    for (int32_t step = 0; step < StepCount; ++step)
    {
        wind.Step();
    }
    for (int32_t i = 0; i < wind.GetChunkCount(); ++i)
    {
        for (const WindVelocity& velocity : GetChunkVelocities(wind, wind.GetChunkCoord(i)))
        {
            CheckVelocity(velocity, ambient, SpeedTolerance);
        }
    }
    CheckVelocity(wind.FindVelocity(WorldPos{ 0.3, -1.7, 2.2 }), ambient, SpeedTolerance);
}

TEST_CASE("FindVelocity gives the ambient wind outside the chunks and for NaN", "[sim][wind]")
{
    Wind wind = MakeWind(ValidDesc);
    CreateRegion(wind);
    const WindVelocity ambient{ -2.0f, 4.0f, 0.0f };
    REQUIRE(wind.Enqueue(SetAmbientWindCommand{ ambient }).HasValue());
    wind.Step();
    CHECK(wind.GetAmbientWind() == ambient);

    CheckVelocity(wind.FindVelocity(WorldPos{ 100.0, 0.0, 0.0 }), ambient, 0.0f);
    CheckVelocity(wind.FindVelocity(WorldPos{ 0.0, 0.0, -1.0e12 }), ambient, 0.0f);
    CheckVelocity(wind.FindVelocity(WorldPos{ std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0 }), ambient, 0.0f);
}

TEST_CASE("FindVelocity gives the ambient wind in a missing chunk next to the faces of other chunks", "[sim][wind]")
{
    // An L of three chunks. The missing one at (1, 1, 0) touches cell (3, 3, z) of chunk (0, 0, 0) at a corner,
    // and that cell has a neighbor on every side, so its faces are not ones that hold the ambient wind
    Wind wind = MakeWind(ValidDesc);
    REQUIRE(wind.CreateChunk(ChunkCoord{ 0, 0, 0 }).HasValue());
    REQUIRE(wind.CreateChunk(ChunkCoord{ 1, 0, 0 }).HasValue());
    REQUIRE(wind.CreateChunk(ChunkCoord{ 0, 1, 0 }).HasValue());

    // Right after the ambient wind changes, the air inside has not caught up with it
    const WindVelocity ambient{ 5.0f, 5.0f, 0.0f };
    REQUIRE(wind.Enqueue(SetAmbientWindCommand{ ambient }).HasValue());
    wind.Step();
    const WorldPos nearCorner{ 4.2, 4.2, 2.0 };
    CheckVelocity(wind.FindVelocity(nearCorner), ambient, 0.0f);
    const WorldPos insideNearCorner{ 3.8, 3.8, 2.0 };
    CHECK_FALSE(wind.FindVelocity(insideNearCorner) == ambient);
}

TEST_CASE("A new ambient wind blows through the whole region", "[sim][wind]")
{
    WindDesc desc = ValidDesc;
    // Enough to reach across the region of 12 cells many times
    desc.PressureIterations = 200;
    Wind wind = MakeWind(desc);
    CreateRegion(wind);

    const WindVelocity ambient{ 5.0f, 0.0f, -2.0f };
    REQUIRE(wind.Enqueue(SetAmbientWindCommand{ ambient }).HasValue());
    // 5 seconds: the change stirs the air near the edges, and the wind carries that out of the region of 12 m in about 2.4 seconds
    constexpr int32_t StepCount = 150;
    for (int32_t step = 0; step < StepCount; ++step)
    {
        wind.Step();
    }
    // Then the air flows in on one side as fast as it flows out on the other, so the middle moves with the ambient wind too
    constexpr float Tolerance = 0.05f;
    for (const WindVelocity& velocity : GetChunkVelocities(wind, ChunkCoord{ 0, 0, 0 }))
    {
        CheckVelocity(velocity, ambient, Tolerance);
    }
    CheckVelocity(wind.FindVelocity(WorldPos{ 0.5, 1.5, -0.5 }), ambient, Tolerance);
}

TEST_CASE("The wind does not depend on the order the chunks were created in", "[sim][wind]")
{
    Wind alongX = MakeWind(ValidDesc);
    Wind alongZ = MakeWind(ValidDesc);
    CreateRegion(alongX, false);
    CreateRegion(alongZ, true);
    const SetAmbientWindCommand command{ WindVelocity{ 4.0f, 1.0f, -0.5f } };
    REQUIRE(alongX.Enqueue(command).HasValue());
    REQUIRE(alongZ.Enqueue(command).HasValue());
    constexpr int32_t StepCount = 5;
    for (int32_t step = 0; step < StepCount; ++step)
    {
        alongX.Step();
        alongZ.Step();
    }
    for (int32_t i = 0; i < alongX.GetChunkCount(); ++i)
    {
        const ChunkCoord chunk = alongX.GetChunkCoord(i);
        const std::vector<WindVelocity> expected = GetChunkVelocities(alongX, chunk);
        const std::vector<WindVelocity> actual = GetChunkVelocities(alongZ, chunk);
        for (std::size_t cell = 0; cell < expected.size(); ++cell)
        {
            CHECK(actual[cell] == expected[cell]);
        }
    }
}
