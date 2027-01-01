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
#include "Support/Steps.h"
#include "Support/WindObstacles.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/CellBoxLayout.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/wind/Wind.h"
#include "fudo/wind/WindCommand.h"
#include "fudo/wind/WindDesc.h"
#include "fudo/wind/WindObstacle.h"
#include "fudo/wind/WindVelocity.h"

using Catch::Approx;
using fudo::core::AxisX;
using fudo::core::CellBox;
using fudo::core::CellBoxLayout;
using fudo::core::CellCoord;
using fudo::core::ErrorCode;
using fudo::core::Result;
using fudo::core::WorldPos;
using fudo::tests::RunSteps;
using fudo::tests::SetSolidBox;
using fudo::wind::MaxWindCellSize;
using fudo::wind::MaxWindPressureIterations;
using fudo::wind::MaxWindSpeed;
using fudo::wind::MinWindCellSize;
using fudo::wind::MinWindOpenShare;
using fudo::wind::RemoveWindForceCommand;
using fudo::wind::SetAmbientWindCommand;
using fudo::wind::SetWindForceCommand;
using fudo::wind::Wind;
using fudo::wind::WindDesc;
using fudo::wind::WindObstacle;
using fudo::wind::WindVelocity;

namespace
{
constexpr double StepSeconds = 1.0 / 30.0;

/** The test region: 12 cells across along each axis, on both sides of the origin. */
constexpr CellBox Region{ CellCoord{ -4, -4, -4 }, CellCoord{ 7, 7, 7 } };

/** 1 m cells over the region, no wind. */
constexpr WindDesc ValidDesc{ 1.0, Region, StepSeconds, 50, WindVelocity{} };

/** The rounding errors of the float velocities (m/s). */
constexpr float SpeedTolerance = 1e-4f;

Wind MakeWind(const WindDesc& desc)
{
    Result<Wind> wind = Wind::Create(desc);
    REQUIRE(wind.HasValue());
    return std::move(*wind);
}

/** The wind at the center of every cell. */
std::vector<WindVelocity> GetVelocities(const Wind& wind)
{
    std::vector<WindVelocity> velocities(static_cast<std::size_t>(wind.GetLayout().GetCellCount()));
    wind.GetVelocities(velocities);
    return velocities;
}

/** The wind that GetVelocities gives for a cell. */
WindVelocity GetCellVelocity(const Wind& wind, const CellCoord& cell)
{
    const CellBoxLayout layout = wind.GetLayout();
    return GetVelocities(wind)[layout.ToIndex(layout.ToLocal(cell))];
}

/** The wind at the center of a cell. */
WindVelocity FindCellVelocity(const Wind& wind, const CellCoord& cell)
{
    return wind.FindVelocity(CellToWorldCenter(wind.GetSpace(), cell));
}

void CheckVelocity(const WindVelocity& actual, const WindVelocity& expected, float tolerance)
{
    CHECK(actual.X == Approx(expected.X).margin(tolerance));
    CHECK(actual.Y == Approx(expected.Y).margin(tolerance));
    CHECK(actual.Z == Approx(expected.Z).margin(tolerance));
}
} // namespace

TEST_CASE("Validate accepts a valid WindDesc and rejects broken values", "[wind]")
{
    CHECK(Validate(ValidDesc).HasValue());

    WindDesc desc = ValidDesc;
    SECTION("a cell size that is not a power of two")
    {
        desc.CellSize = 0.3;
    }
    SECTION("a cell too large for the float calculation")
    {
        desc.CellSize = MaxWindCellSize * 2.0;
    }
    SECTION("a cell too small for the float calculation")
    {
        desc.CellSize = MinWindCellSize / 2.0;
    }
    SECTION("no cells")
    {
        desc.Cells = fudo::core::EmptyCellBox;
    }
    SECTION("more cells than can be counted")
    {
        desc.Cells.Min.X = std::numeric_limits<int32_t>::min();
        desc.Cells.Max.X = std::numeric_limits<int32_t>::max();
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
        desc.PressureIterations = MaxWindPressureIterations + 1;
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

TEST_CASE("Enqueue rejects an ambient wind that is not within MaxWindSpeed", "[wind]")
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

TEST_CASE("A steady ambient wind stays the same everywhere", "[wind]")
{
    const WindVelocity ambient{ 3.0f, -1.0f, 0.5f };
    WindDesc desc = ValidDesc;
    desc.AmbientWind = ambient;
    Wind wind = MakeWind(desc);

    constexpr int32_t StepCount = 20;
    RunSteps(wind, StepCount);
    for (const WindVelocity& velocity : GetVelocities(wind))
    {
        CheckVelocity(velocity, ambient, SpeedTolerance);
    }
    CheckVelocity(wind.FindVelocity(WorldPos{ 0.3, -1.7, 2.2 }), ambient, SpeedTolerance);
}

TEST_CASE("FindVelocity gives the ambient wind outside the region and for NaN", "[wind]")
{
    Wind wind = MakeWind(ValidDesc);
    const WindVelocity ambient{ -2.0f, 4.0f, 0.0f };
    REQUIRE(wind.Enqueue(SetAmbientWindCommand{ ambient }).HasValue());
    wind.Step();
    CHECK(wind.GetAmbientWind() == ambient);

    CheckVelocity(wind.FindVelocity(WorldPos{ 100.0, 0.0, 0.0 }), ambient, 0.0f);
    CheckVelocity(wind.FindVelocity(WorldPos{ 0.0, 0.0, -1.0e12 }), ambient, 0.0f);
    CheckVelocity(wind.FindVelocity(WorldPos{ std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0 }), ambient, 0.0f);
}

TEST_CASE("A new ambient wind blows through the whole region", "[wind]")
{
    Wind wind = MakeWind(ValidDesc);

    const WindVelocity ambient{ 5.0f, 0.0f, -2.0f };
    REQUIRE(wind.Enqueue(SetAmbientWindCommand{ ambient }).HasValue());
    // 5 seconds: the change stirs the air near the edges, and the wind carries that out of the region of 12 m in about 2.4 seconds
    constexpr int32_t StepCount = 150;
    RunSteps(wind, StepCount);
    // Then the air flows in on one side as fast as it flows out on the other, so the middle moves with the ambient wind too
    constexpr float Tolerance = 0.05f;
    ForEachCellInBox(CellBox{ CellCoord{ 0, 0, 0 }, CellCoord{ 3, 3, 3 } },
        [&](const CellCoord& cell) { CheckVelocity(GetCellVelocity(wind, cell), ambient, Tolerance); });
    CheckVelocity(wind.FindVelocity(WorldPos{ 0.5, 1.5, -0.5 }), ambient, Tolerance);
}

TEST_CASE("The wind is the same wherever its cells are in the world", "[wind]")
{
    // Moved by an even number of cells, so the halves of the pressure iterations stay the same too
    const CellCoord offset{ 1000, -2000, 300 };
    const auto move = [&](const CellBox& box) { return CellBox{ box.Min + offset, box.Max + offset }; };
    WindDesc movedDesc = ValidDesc;
    movedDesc.Cells = move(Region);
    Wind wind = MakeWind(ValidDesc);
    Wind moved = MakeWind(movedDesc);
    const CellBox wall{ CellCoord{ 1, -4, -4 }, CellCoord{ 2, 7, 1 } };
    SetSolidBox(wind, wall, 0.75f);
    SetSolidBox(moved, move(wall), 0.75f);
    const SetAmbientWindCommand command{ WindVelocity{ 4.0f, 1.0f, -0.5f } };
    REQUIRE(wind.Enqueue(command).HasValue());
    REQUIRE(moved.Enqueue(command).HasValue());
    constexpr int32_t StepCount = 5;
    RunSteps(wind, StepCount);
    RunSteps(moved, StepCount);
    const std::vector<WindVelocity> expected = GetVelocities(wind);
    const std::vector<WindVelocity> actual = GetVelocities(moved);
    REQUIRE(actual.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        // The positions are in double, so they are rounded in the same way but for the last digits
        CheckVelocity(actual[i], expected[i], SpeedTolerance);
    }
}

TEST_CASE("A region too thin to have cells inside holds the ambient wind", "[wind]")
{
    const int32_t thinAxis = GENERATE(0, 1, 2);
    const int32_t size = GENERATE(1, 2);
    CAPTURE(thinAxis, size);
    const WindVelocity ambient{ 3.0f, -1.0f, 0.5f };
    WindDesc desc = ValidDesc;
    desc.Cells.Max[thinAxis] = desc.Cells.Min[thinAxis] + size - 1;
    desc.AmbientWind = ambient;
    Wind wind = MakeWind(desc);
    REQUIRE(wind.Enqueue(SetWindForceCommand{ 1, WorldPos{ -3.9, -3.9, -3.9 }, WorldPos{ -3.1, -3.1, -3.1 }, WindVelocity{}, 1.0f }).IsSuccess());
    RunSteps(wind, 3);
    for (const WindVelocity& velocity : GetVelocities(wind))
    {
        CheckVelocity(velocity, ambient, 0.0f);
    }
    CheckVelocity(wind.FindVelocity(WorldPos{ -3.7, -3.2, -3.4 }), ambient, SpeedTolerance);
}

TEST_CASE("SetObstacles rejects a broken box or obstacles and sets nothing", "[wind]")
{
    Wind wind = MakeWind(ValidDesc);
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
    // From the last cell of the region to one past it
    checkError(CellBox{ CellCoord{ 7, 0, 0 }, CellCoord{ 8, 0, 0 } }, two, ErrorCode::OutOfRange);
    // A box over the whole range of cell coordinates does not overflow when it is counted
    constexpr int32_t First = std::numeric_limits<int32_t>::min();
    constexpr int32_t Last = std::numeric_limits<int32_t>::max();
    checkError(CellBox{ CellCoord{ First, First, First }, CellCoord{ Last, Last, Last } }, two, ErrorCode::InvalidArgument);

    // Nothing was set: the wind is the same as in a region where nothing was tried
    Wind untouched = MakeWind(ValidDesc);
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

TEST_CASE("A face closed by a thin solid thing stops the wind, though the cells beside it are almost open", "[wind]")
{
    WindDesc desc = ValidDesc;
    constexpr float AmbientSpeed = 5.0f;
    desc.AmbientWind = WindVelocity{ AmbientSpeed, 0.0f, 0.0f };
    Wind wind = MakeWind(desc);
    // A wall a quarter of a cell thick in the cells at X 1, across the whole region along Y and Z,
    // so it closes their faces toward +X and fills a quarter of them
    const CellBox wall{ CellCoord{ 1, -4, -4 }, CellCoord{ 1, 7, 7 } };
    const int64_t wallCellCount = int64_t{ wall.Max.Y - wall.Min.Y + 1 } * (wall.Max.Z - wall.Min.Z + 1);
    const std::vector<WindObstacle> obstacles(static_cast<std::size_t>(wallCellCount), WindObstacle{ 0.25f, { 0.0f, 1.0f, 1.0f } });
    REQUIRE(wind.SetObstacles(wall, obstacles).IsSuccess());
    wind.Step();

    // The faces of the wall have no wind. In the cells, which are not solid, it is still blended from the face before them
    const double cellSize = desc.CellSize;
    const CellCoord cell{ 1, 1, 1 };
    const WorldPos face{ (cell.X + 1.0) * cellSize, (cell.Y + 0.5) * cellSize, (cell.Z + 0.5) * cellSize };
    CHECK(wind.FindVelocity(face).X == Approx(0.0f).margin(1.0e-4f));
    CHECK(FindCellVelocity(wind, cell).X > 0.0f);
}

TEST_CASE("The readings give the average velocity over a half open face, not the faster flow through its open part", "[wind]")
{
    WindDesc desc = ValidDesc;
    constexpr float AmbientSpeed = 5.0f;
    desc.AmbientWind = WindVelocity{ AmbientSpeed, 0.0f, 0.0f };
    Wind wind = MakeWind(desc);
    // The faces toward +X of the cells at X 1 are half open, across the whole region along Y and Z.
    // As much air goes through them as anywhere else along X, so it flows twice as fast through their open half
    constexpr float OpenShare = 0.5f;
    const CellBox layer{ CellCoord{ 1, -4, -4 }, CellCoord{ 1, 7, 7 } };
    const int64_t layerCellCount = int64_t{ layer.Max.Y - layer.Min.Y + 1 } * (layer.Max.Z - layer.Min.Z + 1);
    const std::vector<WindObstacle> obstacles(static_cast<std::size_t>(layerCellCount), WindObstacle{ 0.0f, { OpenShare, 1.0f, 1.0f } });
    REQUIRE(wind.SetObstacles(layer, obstacles).IsSuccess());
    constexpr int32_t StepCount = 10;
    RunSteps(wind, StepCount);

    // As much air goes through the half open face as through the open face before it, so the averages over them are about the same.
    // (Some air leaves the region sideways before the faces, so it is not quite the ambient wind)
    const double cellSize = desc.CellSize;
    const CellCoord cell{ 1, 1, 1 };
    const WorldPos halfOpenFace{ (cell.X + 1.0) * cellSize, (cell.Y + 0.5) * cellSize, (cell.Z + 0.5) * cellSize };
    const WorldPos openFace{ cell.X * cellSize, (cell.Y + 0.5) * cellSize, (cell.Z + 0.5) * cellSize };
    const float openFaceSpeed = wind.FindVelocity(openFace).X;
    REQUIRE(openFaceSpeed > AmbientSpeed / 2.0f);
    CHECK(wind.FindVelocity(halfOpenFace).X == Approx(openFaceSpeed).epsilon(0.1));
    // GetVelocities averages the same faces at the center of the cell
    CHECK(GetCellVelocity(wind, cell).X == Approx(FindCellVelocity(wind, cell).X).margin(SpeedTolerance));
}

TEST_CASE("FindVelocity and GetVelocities agree at the edge of the wind, where no cell holds the faces toward -", "[wind]")
{
    const WindVelocity ambient{ 5.0f, 3.0f, 2.0f };
    WindDesc desc = ValidDesc;
    desc.AmbientWind = ambient;
    Wind wind = MakeWind(desc);
    // The first cell is at the edge along every axis, so no cell holds its faces toward -X, -Y and -Z:
    // they are as open as it leaves them, like its faces toward +
    constexpr float Share = 0.5f;
    const CellCoord cell = Region.Min;
    REQUIRE(wind.SetObstacles(CellBox{ cell, cell }, std::vector<WindObstacle>{ WindObstacle{ 1.0f - Share, { Share, Share, Share } } }).IsSuccess());

    // Before any Step, every face has the ambient wind through its open part
    const WindVelocity expected{ ambient.X * Share, ambient.Y * Share, ambient.Z * Share };
    CheckVelocity(GetCellVelocity(wind, cell), expected, SpeedTolerance);
    CheckVelocity(FindCellVelocity(wind, cell), expected, SpeedTolerance);
    // Outside the region, even right next to the cell, it is still the whole ambient wind
    const double cellSize = desc.CellSize;
    CheckVelocity(wind.FindVelocity(WorldPos{ (cell.X - 0.1) * cellSize, (cell.Y + 0.5) * cellSize, (cell.Z + 0.5) * cellSize }), ambient, 0.0f);
}

TEST_CASE("The revision changes whenever the readings may change", "[wind]")
{
    Wind wind = MakeWind(ValidDesc);
    CHECK(wind.GetRevision() == 0);

    uint64_t lastSeen = wind.GetRevision();
    const auto hasChanged = [&] {
        const bool changed = wind.GetRevision() > lastSeen;
        lastSeen = wind.GetRevision();
        return changed;
    };
    const CellCoord cell{ 0, 0, 0 };
    REQUIRE(wind.SetObstacles(CellBox{ cell, cell }, std::vector<WindObstacle>{ WindObstacle{} }).IsSuccess());
    CHECK(hasChanged());
    wind.Step();
    CHECK(hasChanged());

    // What fails, or waits for the next Step, changes nothing yet
    CHECK(wind.SetObstacles(CellBox{ cell, cell }, std::vector<WindObstacle>{}).HasError());
    REQUIRE(wind.Enqueue(SetAmbientWindCommand{ WindVelocity{ 1.0f, 0.0f, 0.0f } }).IsSuccess());
    CHECK_FALSE(hasChanged());
}

TEST_CASE("A face open by almost nothing is closed, so the wind stays finite", "[wind]")
{
    const float tinyShare = GENERATE(1.0e-40f, MinWindOpenShare / 2.0f);
    WindDesc desc = ValidDesc;
    desc.AmbientWind = WindVelocity{ 5.0f, 0.0f, 0.0f };
    Wind wind = MakeWind(desc);
    // A cell next to the edge where the ambient wind blows in, so its face from the edge holds the ambient wind,
    // and its other faces almost closed (with the faces toward it of the cells before it along Y and Z):
    // the faces that the pressure changes add up to almost nothing
    const CellCoord cell{ -3, 0, 0 };
    const CellBox cells{ CellCoord{ -3, -1, -1 }, cell };
    const std::vector<WindObstacle> almostClosed(4, WindObstacle{ 0.0f, { tinyShare, tinyShare, tinyShare } });
    REQUIRE(wind.SetObstacles(cells, almostClosed).IsSuccess());
    CHECK(*wind.TryGetNextOpenShare(cell, AxisX) == 0.0f);
    constexpr int32_t StepCount = 5;
    RunSteps(wind, StepCount);
    for (const WindVelocity& velocity : GetVelocities(wind))
    {
        REQUIRE(std::isfinite(velocity.X));
        REQUIRE(std::isfinite(velocity.Y));
        REQUIRE(std::isfinite(velocity.Z));
    }

    // A face open by MinWindOpenShare stays open
    REQUIRE(
        wind.SetObstacles(CellBox{ cell, cell }, std::vector<WindObstacle>{ WindObstacle{ 0.0f, { MinWindOpenShare, 1.0f, 1.0f } } }).IsSuccess());
    CHECK(*wind.TryGetNextOpenShare(cell, AxisX) == MinWindOpenShare);
}

TEST_CASE("No wind blows in a solid cell, even at the edge", "[wind]")
{
    const WindVelocity ambient{ 3.0f, -1.0f, 0.5f };
    WindDesc desc = ValidDesc;
    desc.AmbientWind = ambient;
    Wind wind = MakeWind(desc);
    // A solid cell in the interior and one at the corner of the region
    const CellCoord inside{ 1, 1, 1 };
    const CellCoord corner{ -4, -4, -4 };
    SetSolidBox(wind, CellBox{ inside, inside }, 1.0f);
    SetSolidBox(wind, CellBox{ corner, corner }, 1.0f);
    wind.Step();

    CheckVelocity(FindCellVelocity(wind, inside), WindVelocity{}, 0.0f);
    CheckVelocity(GetCellVelocity(wind, corner), WindVelocity{}, 0.0f);
}

TEST_CASE("FindVelocity gives no wind anywhere in a solid cell, even next to an open cell with wind", "[wind]")
{
    const WindVelocity ambient{ 3.0f, -1.0f, 0.5f };
    WindDesc desc = ValidDesc;
    desc.AmbientWind = ambient;
    Wind wind = MakeWind(desc);
    const CellCoord solid{ 1, 1, 1 };
    SetSolidBox(wind, CellBox{ solid, solid }, 1.0f);
    wind.Step();

    const double cellSize = desc.CellSize;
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
    CHECK(FindCellVelocity(wind, partly).X > 0.0f);
}

TEST_CASE("A wall slows the wind behind it and speeds it up above, and a partly solid wall slows it less", "[wind]")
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
        SetSolidBox(wind, wall, share);
        constexpr int32_t StepCount = 45;
        RunSteps(wind, StepCount);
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

/** Pulls hard enough to get close to its wind in a second. */
constexpr float StrongRate = 10.0f;
} // namespace

TEST_CASE("Enqueue rejects a force with a broken box, wind or rate", "[wind]")
{
    Wind wind = MakeWind(ValidDesc);
    const CellCoord inside{ 0, 0, 0 };
    const WindVelocity calm{};

    // The first cell past the region along X
    const int32_t outsideX = Region.Max.X + 1;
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

TEST_CASE("A force pulls the wind in its box its way, drawing the air in before it and blowing it out after it", "[wind]")
{
    WindDesc desc = ValidDesc;
    desc.PressureIterations = 60;
    Wind wind = MakeWind(desc);
    constexpr float ForceSpeed = 3.0f;
    REQUIRE(wind.Enqueue(MakeForce(1, CellCoord{ 0, 0, 0 }, CellCoord{ 1, 1, 1 }, WindVelocity{ ForceSpeed, 0.0f, 0.0f }, StrongRate)).IsSuccess());
    RunSteps(wind, 30);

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

TEST_CASE("A force speeds the wind up over time, faster with a higher rate", "[wind]")
{
    const auto run = [](float rate, int32_t steps) {
        Wind wind = MakeWind(ValidDesc);
        REQUIRE(wind.Enqueue(MakeForce(1, CellCoord{ 0, 0, 0 }, CellCoord{ 1, 1, 1 }, WindVelocity{ 3.0f, 0.0f, 0.0f }, rate)).IsSuccess());
        RunSteps(wind, steps);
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

TEST_CASE("A force with a tiny rate still pulls", "[wind]")
{
    // 1 - exp(-Rate * StepSeconds) would round to 0 at this rate
    constexpr float TinyRate = 1.0e-18f;
    const CellCoord cell{ 0, 0, 0 };
    Wind wind = MakeWind(ValidDesc);
    REQUIRE(wind.Enqueue(MakeForce(1, cell, cell, WindVelocity{ 3.0f, 0.0f, 0.0f }, TinyRate)).IsSuccess());
    wind.Step();
    CHECK(FindCellVelocity(wind, cell).X > 0.0f);
}

TEST_CASE("A force with the Id of one placed replaces it, and a removed force pulls no more", "[wind]")
{
    const CellCoord cell{ 0, 0, 0 };
    Wind wind = MakeWind(ValidDesc);
    REQUIRE(wind.Enqueue(MakeForce(1, cell, cell, WindVelocity{ 3.0f, 0.0f, 0.0f }, StrongRate)).IsSuccess());
    REQUIRE(wind.Enqueue(MakeForce(1, cell, cell, WindVelocity{ 0.0f, -2.0f, 0.0f }, StrongRate)).IsSuccess());
    RunSteps(wind, 10);
    const WindVelocity replaced = FindCellVelocity(wind, cell);
    CAPTURE(replaced.X, replaced.Y, replaced.Z);
    CHECK(replaced.Y < -0.1f);
    CHECK(std::abs(replaced.X) < std::abs(replaced.Y));

    // Placed and removed before the next Step, so it never pulls
    Wind removed = MakeWind(ValidDesc);
    REQUIRE(removed.Enqueue(MakeForce(1, cell, cell, WindVelocity{ 3.0f, 0.0f, 0.0f }, StrongRate)).IsSuccess());
    REQUIRE(removed.Enqueue(RemoveWindForceCommand{ 1 }).IsSuccess());
    RunSteps(removed, 5);
    CheckVelocity(FindCellVelocity(removed, cell), WindVelocity{}, SpeedTolerance);
}

TEST_CASE("Overlapping forces both pull, with the same result whatever order they were placed in", "[wind]")
{
    const CellCoord shared{ 1, 0, 0 };
    const auto run = [&](bool reversed) {
        Wind wind = MakeWind(ValidDesc);
        const SetWindForceCommand first = MakeForce(1, CellCoord{ 0, 0, 0 }, shared, WindVelocity{ 3.0f, 0.0f, 0.0f }, StrongRate);
        const SetWindForceCommand second = MakeForce(2, shared, CellCoord{ 2, 0, 0 }, WindVelocity{ 0.0f, 0.0f, 2.0f }, StrongRate);
        REQUIRE(wind.Enqueue(reversed ? second : first).IsSuccess());
        REQUIRE(wind.Enqueue(reversed ? first : second).IsSuccess());
        RunSteps(wind, 10);
        return std::pair{ FindCellVelocity(wind, shared), GetVelocities(wind) };
    };
    const auto [sharedVelocity, velocities] = run(false);
    CAPTURE(sharedVelocity.X, sharedVelocity.Y, sharedVelocity.Z);
    CHECK(sharedVelocity.X > 0.1f);
    CHECK(sharedVelocity.Z > 0.1f);
    const auto [reversedSharedVelocity, reversedVelocities] = run(true);
    CHECK(velocities == reversedVelocities);
}
