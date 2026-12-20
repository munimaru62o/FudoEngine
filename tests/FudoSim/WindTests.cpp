// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "Support/WindObstacles.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindCommand.h"
#include "fudo/sim/wind/WindObstacle.h"
#include "fudo/sim/wind/WindVelocity.h"

using Catch::Approx;
using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::Result;
using fudo::core::WorldPos;
using fudo::sim::MaxPressureIterations;
using fudo::sim::MaxWindCellSize;
using fudo::sim::MaxWindSpeed;
using fudo::sim::MinOpenShare;
using fudo::sim::MinWindCellSize;
using fudo::sim::RemoveWindForceCommand;
using fudo::sim::SetAmbientWindCommand;
using fudo::sim::SetWindForceCommand;
using fudo::sim::Wind;
using fudo::sim::WindDesc;
using fudo::sim::WindObstacle;
using fudo::sim::WindVelocity;
using fudo::tests::SetSolidBox;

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

/** The wind at the center of a cell. */
WindVelocity FindCellVelocity(const Wind& wind, const CellCoord& cell)
{
    const double cellSize = wind.GetSpace().CellSize;
    return wind.FindVelocity(WorldPos{ (cell.X + 0.5) * cellSize, (cell.Y + 0.5) * cellSize, (cell.Z + 0.5) * cellSize });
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
    const CellBox wall{ CellCoord{ 1, -4, -4 }, CellCoord{ 2, 7, 1 } };
    SetSolidBox(alongX, wall, 0.75f);
    SetSolidBox(alongZ, wall, 0.75f);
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

TEST_CASE("SetObstacles rejects a broken box or obstacles and sets nothing", "[sim][wind]")
{
    Wind wind = MakeWind(ValidDesc);
    CreateRegion(wind);
    const CellBox box{ CellCoord{ 0, 0, 0 }, CellCoord{ 1, 0, 0 } };
    const WindObstacle solid{ 1.0f, { 0.0f, 0.0f, 0.0f } };
    const std::vector<WindObstacle> two(2, solid);
    constexpr float NaN = std::numeric_limits<float>::quiet_NaN();

    const auto checkError = [&](const CellBox& cells, std::span<const WindObstacle> obstacles, ErrorCode code) {
        const fudo::core::ValidationResult result = wind.SetObstacles(cells, obstacles);
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == code);
    };
    checkError(CellBox{ CellCoord{ 1, 0, 0 }, CellCoord{ 0, 0, 0 } }, {}, ErrorCode::InvalidArgument);
    checkError(box, std::vector<WindObstacle>(1, solid), ErrorCode::InvalidArgument);
    checkError(box, std::vector<WindObstacle>(3, solid), ErrorCode::InvalidArgument);
    checkError(box, std::vector<WindObstacle>{ solid, WindObstacle{ 1.5f } }, ErrorCode::InvalidArgument);
    checkError(box, std::vector<WindObstacle>{ WindObstacle{ -0.5f }, solid }, ErrorCode::InvalidArgument);
    checkError(box, std::vector<WindObstacle>{ solid, WindObstacle{ NaN } }, ErrorCode::InvalidArgument);
    checkError(box, std::vector<WindObstacle>{ solid, WindObstacle{ 0.0f, { 1.0f, 1.5f, 1.0f } } }, ErrorCode::InvalidArgument);
    checkError(box, std::vector<WindObstacle>{ solid, WindObstacle{ 0.0f, { 1.0f, 1.0f, -0.5f } } }, ErrorCode::InvalidArgument);
    checkError(box, std::vector<WindObstacle>{ WindObstacle{ 0.0f, { NaN, 1.0f, 1.0f } }, solid }, ErrorCode::InvalidArgument);
    // From the last cell of the region into a missing chunk
    checkError(CellBox{ CellCoord{ 7, 0, 0 }, CellCoord{ 8, 0, 0 } }, two, ErrorCode::OutOfRange);
    // A box over the whole range of cell coordinates does not overflow when it is counted
    constexpr int32_t First = std::numeric_limits<int32_t>::min();
    constexpr int32_t Last = std::numeric_limits<int32_t>::max();
    checkError(CellBox{ CellCoord{ First, First, First }, CellCoord{ Last, Last, Last } }, two, ErrorCode::InvalidArgument);

    // Nothing was set: the wind is the same as in a region where nothing was tried
    Wind untouched = MakeWind(ValidDesc);
    CreateRegion(untouched);
    const SetAmbientWindCommand command{ WindVelocity{ 2.0f, 0.0f, 0.0f } };
    REQUIRE(wind.Enqueue(command).HasValue());
    REQUIRE(untouched.Enqueue(command).HasValue());
    wind.Step();
    untouched.Step();
    for (const CellCoord& cell : { CellCoord{ 0, 0, 0 }, CellCoord{ 1, 0, 0 }, CellCoord{ 7, 0, 0 } })
    {
        CHECK(FindCellVelocity(wind, cell) == FindCellVelocity(untouched, cell));
    }
}

TEST_CASE("A face closed by a thin solid thing stops the wind, though the cells beside it are almost open", "[sim][wind]")
{
    WindDesc desc = ValidDesc;
    constexpr float AmbientSpeed = 5.0f;
    desc.AmbientWind = WindVelocity{ AmbientSpeed, 0.0f, 0.0f };
    Wind wind = MakeWind(desc);
    CreateRegion(wind);
    // A wall a quarter of a cell thick in the cells at X 1, across the whole region along Y and Z,
    // so it closes their faces toward +X and fills a quarter of them
    const CellBox wall{ CellCoord{ 1, -4, -4 }, CellCoord{ 1, 7, 7 } };
    const int64_t wallCellCount = int64_t{ wall.Max.Y - wall.Min.Y + 1 } * (wall.Max.Z - wall.Min.Z + 1);
    const std::vector<WindObstacle> obstacles(static_cast<std::size_t>(wallCellCount), WindObstacle{ 0.25f, { 0.0f, 1.0f, 1.0f } });
    REQUIRE(wind.SetObstacles(wall, obstacles).IsSuccess());
    wind.Step();

    // The faces of the wall have no wind. In the cells, which are not solid, it is still blended from the face before them
    const double cellSize = desc.Space.CellSize;
    const CellCoord cell{ 1, 1, 1 };
    const WorldPos face{ (cell.X + 1.0) * cellSize, (cell.Y + 0.5) * cellSize, (cell.Z + 0.5) * cellSize };
    CHECK(wind.FindVelocity(face).X == Approx(0.0f).margin(1.0e-4f));
    CHECK(FindCellVelocity(wind, cell).X > 0.0f);
}

TEST_CASE("The readings give the average velocity over a half open face, not the faster flow through its open part", "[sim][wind]")
{
    WindDesc desc = ValidDesc;
    constexpr float AmbientSpeed = 5.0f;
    desc.AmbientWind = WindVelocity{ AmbientSpeed, 0.0f, 0.0f };
    Wind wind = MakeWind(desc);
    CreateRegion(wind);
    // The faces toward +X of the cells at X 1 are half open, across the whole region along Y and Z.
    // As much air goes through them as anywhere else along X, so it flows twice as fast through their open half
    constexpr float OpenShare = 0.5f;
    const CellBox layer{ CellCoord{ 1, -4, -4 }, CellCoord{ 1, 7, 7 } };
    const int64_t layerCellCount = int64_t{ layer.Max.Y - layer.Min.Y + 1 } * (layer.Max.Z - layer.Min.Z + 1);
    const std::vector<WindObstacle> obstacles(static_cast<std::size_t>(layerCellCount), WindObstacle{ 0.0f, { OpenShare, 1.0f, 1.0f } });
    REQUIRE(wind.SetObstacles(layer, obstacles).IsSuccess());
    constexpr int32_t StepCount = 10;
    for (int32_t step = 0; step < StepCount; ++step)
    {
        wind.Step();
    }

    // As much air goes through the half open face as through the open face before it, so the averages over them are about the same.
    // (Some air leaves the region sideways before the faces, so it is not quite the ambient wind)
    const double cellSize = desc.Space.CellSize;
    const CellCoord cell{ 1, 1, 1 };
    const WorldPos halfOpenFace{ (cell.X + 1.0) * cellSize, (cell.Y + 0.5) * cellSize, (cell.Z + 0.5) * cellSize };
    const WorldPos openFace{ cell.X * cellSize, (cell.Y + 0.5) * cellSize, (cell.Z + 0.5) * cellSize };
    const float openFaceSpeed = wind.FindVelocity(openFace).X;
    REQUIRE(openFaceSpeed > AmbientSpeed / 2.0f);
    CHECK(wind.FindVelocity(halfOpenFace).X == Approx(openFaceSpeed).epsilon(0.1));
    // GetVelocities averages the same faces at the center of the cell. The chunk is from 0 to 3, so the cell is at 1, 1, 1 in it
    const std::size_t index = static_cast<std::size_t>(fudo::core::LocalToIndex(desc.Space, cell));
    CHECK(GetChunkVelocities(wind, ChunkCoord{ 0, 0, 0 })[index].X == Approx(FindCellVelocity(wind, cell).X).margin(SpeedTolerance));
}

TEST_CASE("FindVelocity and GetVelocities agree at the edge of the wind, where no cell holds the faces toward -", "[sim][wind]")
{
    const WindVelocity ambient{ 5.0f, 3.0f, 2.0f };
    WindDesc desc = ValidDesc;
    desc.AmbientWind = ambient;
    Wind wind = MakeWind(desc);
    const ChunkCoord chunk{ 0, 0, 0 };
    REQUIRE(wind.CreateChunk(chunk).IsSuccess());
    // The first cell of the chunk is at the edge along every axis, so no cell holds its faces toward -X, -Y and -Z:
    // they are as open as it leaves them, like its faces toward +
    constexpr float Share = 0.5f;
    const CellCoord cell{ 0, 0, 0 };
    REQUIRE(wind.SetObstacles(CellBox{ cell, cell }, std::vector<WindObstacle>{ WindObstacle{ 1.0f - Share, { Share, Share, Share } } }).IsSuccess());

    // Before any Step, every face has the ambient wind through its open part
    const WindVelocity expected{ ambient.X * Share, ambient.Y * Share, ambient.Z * Share };
    CheckVelocity(GetChunkVelocities(wind, chunk)[0], expected, SpeedTolerance);
    CheckVelocity(FindCellVelocity(wind, cell), expected, SpeedTolerance);
    // Outside the chunks, even right next to the cell, it is still the whole ambient wind
    const double cellSize = desc.Space.CellSize;
    CheckVelocity(wind.FindVelocity(WorldPos{ -0.1 * cellSize, 0.5 * cellSize, 0.5 * cellSize }), ambient, 0.0f);
}

TEST_CASE("The revision changes whenever the readings may change", "[sim][wind]")
{
    Wind wind = MakeWind(ValidDesc);
    CHECK(wind.GetRevision() == 0);

    uint64_t lastSeen = wind.GetRevision();
    const auto hasChanged = [&] {
        const bool changed = wind.GetRevision() > lastSeen;
        lastSeen = wind.GetRevision();
        return changed;
    };
    const ChunkCoord chunk{ 0, 0, 0 };
    REQUIRE(wind.CreateChunk(chunk).IsSuccess());
    CHECK(hasChanged());
    const CellCoord cell{ 0, 0, 0 };
    REQUIRE(wind.SetObstacles(CellBox{ cell, cell }, std::vector<WindObstacle>{ WindObstacle{} }).IsSuccess());
    CHECK(hasChanged());
    wind.Step();
    CHECK(hasChanged());

    // What fails, or waits for the next Step, changes nothing yet
    CHECK(wind.CreateChunk(chunk).HasError());
    CHECK(wind.SetObstacles(CellBox{ cell, cell }, std::vector<WindObstacle>{}).HasError());
    REQUIRE(wind.Enqueue(SetAmbientWindCommand{ WindVelocity{ 1.0f, 0.0f, 0.0f } }).IsSuccess());
    CHECK_FALSE(hasChanged());
}

TEST_CASE("A face open by almost nothing is closed, so the wind stays finite", "[sim][wind]")
{
    const float tinyShare = GENERATE(1.0e-40f, MinOpenShare / 2.0f);
    WindDesc desc = ValidDesc;
    desc.AmbientWind = WindVelocity{ 5.0f, 0.0f, 0.0f };
    Wind wind = MakeWind(desc);
    CreateRegion(wind);
    // A cell next to the edge where the ambient wind blows in, so its face from the edge holds the ambient wind,
    // and its other faces almost closed (with the faces toward it of the cells before it along Y and Z):
    // the faces that the pressure changes add up to almost nothing
    const CellCoord cell{ -3, 0, 0 };
    const CellBox cells{ CellCoord{ -3, -1, -1 }, cell };
    const std::vector<WindObstacle> almostClosed(4, WindObstacle{ 0.0f, { tinyShare, tinyShare, tinyShare } });
    REQUIRE(wind.SetObstacles(cells, almostClosed).IsSuccess());
    CHECK(*wind.TryGetNextOpenShare(cell, 0) == 0.0f);
    constexpr int32_t StepCount = 5;
    for (int32_t step = 0; step < StepCount; ++step)
    {
        wind.Step();
    }
    for (int32_t i = 0; i < wind.GetChunkCount(); ++i)
    {
        for (const WindVelocity& velocity : GetChunkVelocities(wind, wind.GetChunkCoord(i)))
        {
            REQUIRE(std::isfinite(velocity.X));
            REQUIRE(std::isfinite(velocity.Y));
            REQUIRE(std::isfinite(velocity.Z));
        }
    }

    // A face open by MinOpenShare stays open
    REQUIRE(wind.SetObstacles(CellBox{ cell, cell }, std::vector<WindObstacle>{ WindObstacle{ 0.0f, { MinOpenShare, 1.0f, 1.0f } } }).IsSuccess());
    CHECK(*wind.TryGetNextOpenShare(cell, 0) == MinOpenShare);
}

TEST_CASE("No wind blows in a solid cell, even at the edge", "[sim][wind]")
{
    const WindVelocity ambient{ 3.0f, -1.0f, 0.5f };
    WindDesc desc = ValidDesc;
    desc.AmbientWind = ambient;
    Wind wind = MakeWind(desc);
    CreateRegion(wind);
    // A solid cell in the interior and one at the corner of the region
    const CellCoord inside{ 1, 1, 1 };
    const CellCoord corner{ -4, -4, -4 };
    SetSolidBox(wind, CellBox{ inside, inside }, 1.0f);
    SetSolidBox(wind, CellBox{ corner, corner }, 1.0f);
    wind.Step();

    CheckVelocity(FindCellVelocity(wind, inside), WindVelocity{}, 0.0f);
    // The first cell of the chunk at the corner of the region
    CheckVelocity(GetChunkVelocities(wind, ChunkCoord{ -1, -1, -1 })[0], WindVelocity{}, 0.0f);
}

TEST_CASE("FindVelocity gives no wind anywhere in a solid cell, even next to an open cell with wind", "[sim][wind]")
{
    const WindVelocity ambient{ 3.0f, -1.0f, 0.5f };
    WindDesc desc = ValidDesc;
    desc.AmbientWind = ambient;
    Wind wind = MakeWind(desc);
    CreateRegion(wind);
    const CellCoord solid{ 1, 1, 1 };
    SetSolidBox(wind, CellBox{ solid, solid }, 1.0f);
    wind.Step();

    const double cellSize = desc.Space.CellSize;
    // Near the side toward +Y, where the faces blended include the open cell beyond it,
    // which has wind (unlike the cell behind it along X, which it shelters)
    const WorldPos nearOpen{ (solid.X + 0.5) * cellSize, (solid.Y + 0.99) * cellSize, (solid.Z + 0.5) * cellSize };
    const WorldPos beyond{ (solid.X + 0.5) * cellSize, (solid.Y + 1.5) * cellSize, (solid.Z + 0.5) * cellSize };
    REQUIRE(wind.FindVelocity(beyond).X > ambient.X / 2.0f);
    CHECK(wind.FindVelocity(nearOpen) == WindVelocity{});
    // A partly solid cell is blended as before
    const CellCoord partly{ 3, 1, 1 };
    SetSolidBox(wind, CellBox{ partly, partly }, 0.5f);
    wind.Step();
    CHECK(wind.FindVelocity(WorldPos{ (partly.X + 0.5) * cellSize, (partly.Y + 0.5) * cellSize, (partly.Z + 0.5) * cellSize }).X > 0.0f);
}

TEST_CASE("A wall slows the wind behind it and speeds it up above, and a partly solid wall slows it less", "[sim][wind]")
{
    WindDesc desc = ValidDesc;
    // Enough for the wind to go around the wall in this small region, and few, so the test is quick
    desc.PressureIterations = 60;
    constexpr float AmbientSpeed = 5.0f;
    desc.AmbientWind = WindVelocity{ AmbientSpeed, 0.0f, 0.0f };
    // A wall across the whole region along Y, from the bottom up to the middle along Z
    const CellBox wall{ CellCoord{ 1, -4, -4 }, CellCoord{ 1, 7, 1 } };
    const CellCoord behind{ 2, 1, -2 };
    const CellCoord above{ 1, 1, 3 };

    // The speeds along X behind and above the wall, after 1.5 seconds
    const auto blowPastWall = [&](float share) {
        Wind wind = MakeWind(desc);
        CreateRegion(wind);
        SetSolidBox(wind, wall, share);
        constexpr int32_t StepCount = 45;
        for (int32_t step = 0; step < StepCount; ++step)
        {
            wind.Step();
        }
        return std::pair{ FindCellVelocity(wind, behind).X, FindCellVelocity(wind, above).X };
    };
    const auto [openBehind, openAbove] = blowPastWall(0.0f);
    const auto [partlySolidBehind, partlySolidAbove] = blowPastWall(0.5f);
    const auto [solidBehind, solidAbove] = blowPastWall(1.0f);
    CAPTURE(openBehind, partlySolidBehind, solidBehind, openAbove, partlySolidAbove, solidAbove);

    constexpr float Tolerance = 0.05f;
    CHECK(openBehind == Approx(AmbientSpeed).margin(Tolerance));
    CHECK(openAbove == Approx(AmbientSpeed).margin(Tolerance));
    // Almost no wind right behind a solid wall. The air that it stops goes over it
    CHECK(solidBehind < AmbientSpeed * 0.1f);
    CHECK(solidAbove > AmbientSpeed + Tolerance);
    // A partly solid wall lets some air through, so less goes over it
    CHECK(solidBehind < partlySolidBehind);
    CHECK(partlySolidBehind < openBehind);
    CHECK(partlySolidAbove > openAbove + Tolerance);
    CHECK(partlySolidAbove < solidAbove - Tolerance);
}

namespace
{
/** A force over the cells from first to last of a wind with 1 m cells. */
SetWindForceCommand MakeForce(uint32_t id, const CellCoord& first, const CellCoord& last, const WindVelocity& wind, float rate)
{
    return SetWindForceCommand{
        id,
        WorldPos{ static_cast<double>(first.X), static_cast<double>(first.Y), static_cast<double>(first.Z) },
        WorldPos{ last.X + 1.0, last.Y + 1.0, last.Z + 1.0 },
        wind,
        rate,
    };
}

void Steps(Wind& wind, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
    {
        wind.Step();
    }
}

/** Pulls hard enough to get close to its wind in a second. */
constexpr float StrongRate = 10.0f;
} // namespace

TEST_CASE("Enqueue rejects a force with a broken box, wind or rate", "[sim][wind]")
{
    Wind wind = MakeWind(ValidDesc);
    CreateRegion(wind);
    const CellCoord inside{ 0, 0, 0 };
    const WindVelocity calm{};

    // The first cell past the region along X
    const int32_t outsideX = fudo::core::GetChunkSizeInCells(ValidDesc.Space) * (RegionLast + 1);
    CHECK(wind.Enqueue(MakeForce(1, inside, CellCoord{ outsideX, 0, 0 }, calm, StrongRate)).GetError().Code == ErrorCode::OutOfRange);
    CHECK(wind.Enqueue(SetWindForceCommand{ 1, WorldPos{ 0.1, 0.1, 0.1 }, WorldPos{ 0.4, 0.4, 0.4 }, calm, StrongRate }).GetError().Code
        == ErrorCode::InvalidArgument);
    const float speed = GENERATE(MaxWindSpeed * 2.0f, std::numeric_limits<float>::quiet_NaN());
    CAPTURE(speed);
    CHECK(wind.Enqueue(MakeForce(1, inside, inside, WindVelocity{ 0.0f, speed, 0.0f }, StrongRate)).GetError().Code == ErrorCode::InvalidArgument);
    const float rate = GENERATE(0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    CAPTURE(rate);
    CHECK(wind.Enqueue(MakeForce(1, inside, inside, calm, rate)).GetError().Code == ErrorCode::InvalidArgument);

    CHECK(wind.Enqueue(RemoveWindForceCommand{ 7 }).IsSuccess());
}

TEST_CASE("A force pulls the wind in its box its way, drawing the air in before it and blowing it out after it", "[sim][wind]")
{
    WindDesc desc = ValidDesc;
    desc.PressureIterations = 60;
    Wind wind = MakeWind(desc);
    CreateRegion(wind);
    constexpr float ForceSpeed = 3.0f;
    REQUIRE(wind.Enqueue(MakeForce(1, CellCoord{ 0, 0, 0 }, CellCoord{ 1, 1, 1 }, WindVelocity{ ForceSpeed, 0.0f, 0.0f }, StrongRate)).IsSuccess());
    Steps(wind, 30);

    const WindVelocity inBox = FindCellVelocity(wind, CellCoord{ 0, 1, 0 });
    const float before = FindCellVelocity(wind, CellCoord{ -2, 0, 0 }).X;
    const float after = FindCellVelocity(wind, CellCoord{ 3, 0, 0 }).X;
    const float aside = FindCellVelocity(wind, CellCoord{ 0, -3, 0 }).X;
    CAPTURE(inBox.X, inBox.Y, inBox.Z, before, after, aside);
    // Along the force, and not faster than it. The pressure slows it where the air around has to make way
    CHECK(inBox.X > ForceSpeed * 0.3f);
    CHECK(inBox.X <= ForceSpeed + SpeedTolerance);
    CHECK(before > 0.1f);
    CHECK(after > 0.1f);
    // Far less wind beside the box than in line with it
    CHECK(std::abs(aside) < after);
}

TEST_CASE("A force speeds the wind up over time, faster with a higher rate", "[sim][wind]")
{
    const auto run = [](float rate, int32_t steps) {
        Wind wind = MakeWind(ValidDesc);
        CreateRegion(wind);
        REQUIRE(wind.Enqueue(MakeForce(1, CellCoord{ 0, 0, 0 }, CellCoord{ 1, 1, 1 }, WindVelocity{ 3.0f, 0.0f, 0.0f }, rate)).IsSuccess());
        Steps(wind, steps);
        return FindCellVelocity(wind, CellCoord{ 0, 0, 0 }).X;
    };
    const float weakEarly = run(1.0f, 5);
    const float weakLater = run(1.0f, 30);
    const float strongEarly = run(StrongRate, 5);
    CAPTURE(weakEarly, weakLater, strongEarly);
    CHECK(weakEarly > 0.0f);
    CHECK(weakLater > weakEarly);
    CHECK(strongEarly > weakEarly);
}

TEST_CASE("A force with a tiny rate still pulls", "[sim][wind]")
{
    // 1 - exp(-Rate * StepSeconds) would round to 0 at this rate
    constexpr float TinyRate = 1.0e-18f;
    const CellCoord cell{ 0, 0, 0 };
    Wind wind = MakeWind(ValidDesc);
    CreateRegion(wind);
    REQUIRE(wind.Enqueue(MakeForce(1, cell, cell, WindVelocity{ 3.0f, 0.0f, 0.0f }, TinyRate)).IsSuccess());
    wind.Step();
    CHECK(FindCellVelocity(wind, cell).X > 0.0f);
}

TEST_CASE("A force with the Id of one placed replaces it, and a removed force pulls no more", "[sim][wind]")
{
    const CellCoord cell{ 0, 0, 0 };
    Wind wind = MakeWind(ValidDesc);
    CreateRegion(wind);
    REQUIRE(wind.Enqueue(MakeForce(1, cell, cell, WindVelocity{ 3.0f, 0.0f, 0.0f }, StrongRate)).IsSuccess());
    REQUIRE(wind.Enqueue(MakeForce(1, cell, cell, WindVelocity{ 0.0f, -2.0f, 0.0f }, StrongRate)).IsSuccess());
    Steps(wind, 10);
    const WindVelocity replaced = FindCellVelocity(wind, cell);
    CAPTURE(replaced.X, replaced.Y, replaced.Z);
    CHECK(replaced.Y < -0.1f);
    CHECK(std::abs(replaced.X) < std::abs(replaced.Y));

    // Placed and removed before the next Step, so it never pulls
    Wind removed = MakeWind(ValidDesc);
    CreateRegion(removed);
    REQUIRE(removed.Enqueue(MakeForce(1, cell, cell, WindVelocity{ 3.0f, 0.0f, 0.0f }, StrongRate)).IsSuccess());
    REQUIRE(removed.Enqueue(RemoveWindForceCommand{ 1 }).IsSuccess());
    Steps(removed, 5);
    CheckVelocity(FindCellVelocity(removed, cell), WindVelocity{}, SpeedTolerance);
}

TEST_CASE("Overlapping forces both pull, with the same result whatever order they were placed in", "[sim][wind]")
{
    const CellCoord shared{ 1, 0, 0 };
    const auto run = [&](bool reversed) {
        Wind wind = MakeWind(ValidDesc);
        CreateRegion(wind);
        const SetWindForceCommand first = MakeForce(1, CellCoord{ 0, 0, 0 }, shared, WindVelocity{ 3.0f, 0.0f, 0.0f }, StrongRate);
        const SetWindForceCommand second = MakeForce(2, shared, CellCoord{ 2, 0, 0 }, WindVelocity{ 0.0f, 0.0f, 2.0f }, StrongRate);
        REQUIRE(wind.Enqueue(reversed ? second : first).IsSuccess());
        REQUIRE(wind.Enqueue(reversed ? first : second).IsSuccess());
        Steps(wind, 10);
        return std::pair{ FindCellVelocity(wind, shared), GetChunkVelocities(wind, ChunkCoord{ 0, 0, 0 }) };
    };
    const auto [sharedVelocity, chunkVelocities] = run(false);
    CAPTURE(sharedVelocity.X, sharedVelocity.Y, sharedVelocity.Z);
    CHECK(sharedVelocity.X > 0.1f);
    CHECK(sharedVelocity.Z > 0.1f);
    const auto [reversedSharedVelocity, reversedChunkVelocities] = run(true);
    CHECK(chunkVelocities == reversedChunkVelocities);
}
