// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "Support/Gravity.h"
#include "Support/Steps.h"
#include "WaterFlow.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/Water.h"
#include "fudo/water/WaterCommand.h"

using Catch::Approx;
using fudo::core::ColumnBox;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnCoord;
using fudo::core::ColumnSpace;
using fudo::core::ErrorCode;
using fudo::core::Result;
using fudo::core::WorldPos;
using fudo::tests::EarthGravity;
using fudo::tests::RunSteps;
using fudo::water::AddWaterCommand;
using fudo::water::MaxAddedWaterDepth;
using fudo::water::MaxWaterGroundHeight;
using fudo::water::RemoveWaterDrainCommand;
using fudo::water::RemoveWaterSourceCommand;
using fudo::water::SetWaterDrainCommand;
using fudo::water::SetWaterSourceCommand;
using fudo::water::Water;
using fudo::water::WaterDesc;
using fudo::water::WaterSurface;
using fudo::water::WaterVelocity;

namespace
{
constexpr double StepSeconds = 1.0 / 30.0;

/** 1 m columns, 4 per chunk side. */
constexpr WaterDesc ValidDesc{ ColumnSpace{ 1.0, 2 }, StepSeconds, 1.0, 0.5 };

/** Typical for a river. */
constexpr double RiverFriction = 0.013;

/** Typical for a game, and for the slow flows that are left when water calms down. */
constexpr double TypicalRestFlow = 1e-5;

/** The test area: columns from -8 to 7 on each axis. It has the same columns for every ChunkShift up to 3. */
constexpr int32_t AreaFirst = -8;
constexpr int32_t AreaLast = 7;
constexpr int32_t AreaSize = AreaLast - AreaFirst + 1;
constexpr ColumnBox Area{ ColumnCoord{ AreaFirst, AreaFirst }, ColumnCoord{ AreaLast, AreaLast } };

/** The rounding errors of float depths, as a part of the total. */
constexpr double VolumeTolerance = 1e-4;

Water MakeWater(const WaterDesc& desc)
{
    Result<Water> water = Water::Create(desc, EarthGravity);
    REQUIRE(water.HasValue());
    return std::move(*water);
}

/** The ground heights of a chunk, from groundAt(column). */
template <class Fn>
std::vector<float> MakeGround(const ColumnSpace& space, const ColumnChunkCoord& chunk, Fn&& groundAt)
{
    std::vector<float> heights;
    for (int32_t i = 0; i < GetCellsPerChunk(space); ++i)
    {
        heights.push_back(groundAt(ChunkToCell(space, chunk) + IndexToLocal(space, i)));
    }
    return heights;
}

/** The chunks of the test area. */
std::vector<ColumnChunkCoord> GetAreaChunks(const ColumnSpace& space)
{
    const ColumnChunkCoord first = CellToChunk(space, ColumnCoord{ AreaFirst, AreaFirst });
    const ColumnChunkCoord last = CellToChunk(space, ColumnCoord{ AreaLast, AreaLast });
    std::vector<ColumnChunkCoord> chunks;
    for (int32_t y = first.Y; y <= last.Y; ++y)
    {
        for (int32_t x = first.X; x <= last.X; ++x)
        {
            chunks.push_back(ColumnChunkCoord{ x, y });
        }
    }
    return chunks;
}

/** Water over the test area, with the ground from groundAt(column). */
template <class Fn>
Water MakeArea(const WaterDesc& desc, Fn&& groundAt, bool reverseChunks = false)
{
    Water water = MakeWater(desc);
    std::vector<ColumnChunkCoord> chunks = GetAreaChunks(desc.Space);
    if (reverseChunks)
    {
        std::reverse(chunks.begin(), chunks.end());
    }
    for (const ColumnChunkCoord& chunk : chunks)
    {
        const std::vector<float> ground = MakeGround(desc.Space, chunk, groundAt);
        REQUIRE(water.CreateChunk(chunk, ground).IsSuccess());
    }
    return water;
}

float FlatGround(const ColumnCoord&)
{
    return 0.0f;
}

/** A slope down along X with a pit and a wall, so water speeds up, falls in, and is stopped. */
float RoughGround(const ColumnCoord& column)
{
    if (column.X == 5)
    {
        return 20.0f;
    }
    if (column.X >= 1 && column.X <= 2 && column.Y >= -2 && column.Y <= 1)
    {
        return -2.0f;
    }
    return static_cast<float>(-column.X) * 0.25f;
}

void Add(Water& water, const ColumnCoord& column, float volume)
{
    const double size = water.GetSpace().CellSize;
    const WorldPos center{ (column.X + 0.5) * size, (column.Y + 0.5) * size, 0.0 };
    REQUIRE(water.Enqueue(AddWaterCommand{ center, volume }).IsSuccess());
}

/** The depth of every column of the test area, always in the same order. */
std::vector<float> GetDepths(const Water& water)
{
    std::vector<float> depths;
    ForEachColumnInBox(Area, [&](const ColumnCoord& column) { depths.push_back(water.GetDepth(column)); });
    return depths;
}

/** The place of a column in the arrays with every column of the test area: along X first, then Y. */
std::size_t GetAreaIndex(const ColumnCoord& column)
{
    return static_cast<std::size_t>(column.Y - AreaFirst) * static_cast<std::size_t>(AreaSize) + static_cast<std::size_t>(column.X - AreaFirst);
}

/** The velocity of every column of the test area, read chunk by chunk with GetVelocities, in the order of GetDepths. */
std::vector<WaterVelocity> GetVelocities(const Water& water)
{
    const ColumnSpace& space = water.GetSpace();
    std::vector<WaterVelocity> chunkVelocities(static_cast<std::size_t>(GetCellsPerChunk(space)));
    std::vector<WaterVelocity> velocities(static_cast<std::size_t>(AreaSize) * static_cast<std::size_t>(AreaSize));
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        water.GetVelocities(i, chunkVelocities);
        const ColumnCoord firstColumn = ChunkToCell(space, water.GetDepthView(i).GetCoord());
        for (int32_t index = 0; index < GetCellsPerChunk(space); ++index)
        {
            velocities[GetAreaIndex(firstColumn + IndexToLocal(space, index))] = chunkVelocities[static_cast<std::size_t>(index)];
        }
    }
    return velocities;
}

/** The velocity of one column of the test area. */
WaterVelocity GetVelocity(const Water& water, const ColumnCoord& column)
{
    return GetVelocities(water)[GetAreaIndex(column)];
}

double GetTotalDepth(const Water& water)
{
    double total = 0.0;
    for (const float depth : GetDepths(water))
    {
        total += depth;
    }
    return total;
}
} // namespace

TEST_CASE("Water is created only from valid settings", "[water]")
{
    CHECK(Water::Create(ValidDesc, EarthGravity).HasValue());

    const double bad = GENERATE(0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity());
    CAPTURE(bad);
    WaterDesc space = ValidDesc;
    space.Space.CellSize = bad;
    WaterDesc step = ValidDesc;
    step.StepSeconds = bad;
    WaterDesc pipe = ValidDesc;
    pipe.PipeDepth = bad;
    WaterDesc damping = ValidDesc;
    damping.FlowDamping = bad;
    WaterDesc friction = ValidDesc;
    friction.BottomFriction = bad;
    WaterDesc rest = ValidDesc;
    rest.RestFlow = bad;
    CHECK(Validate(space, EarthGravity).HasError());
    CHECK(Validate(step, EarthGravity).HasError());
    CHECK(Validate(pipe, EarthGravity).HasError());
    CHECK(Validate(damping, EarthGravity).HasError() == (bad != 0.0)); // Only no damping at all is allowed
    CHECK(Validate(friction, EarthGravity).HasError() == (bad != 0.0));
    CHECK(Validate(rest, EarthGravity).HasError() == (bad != 0.0));
    CHECK(Validate(ValidDesc, bad).HasError());
    CHECK(Validate(WaterDesc{}, EarthGravity).HasError());
}

TEST_CASE("A step that is too long for the settings is rejected", "[water]")
{
    WaterDesc desc = ValidDesc;
    desc.StepSeconds = 0.25;
    const auto result = Water::Create(desc, EarthGravity);
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::InvalidArgument);

    desc.Space.CellSize = 2.0; // Larger columns allow a longer step
    CHECK(Water::Create(desc, EarthGravity).HasValue());
    // Stronger gravity makes waves faster, so it needs a shorter step
    CHECK(Water::Create(desc, 4.0 * EarthGravity).HasError());
}

TEST_CASE("Settings with factors out of range are rejected", "[water]")
{
    // Each passes the check of the step, where a very large value and a very small one cancel out
    const WaterDesc desc = GENERATE(WaterDesc{ ColumnSpace{ 1.0, 2 }, 1e40, 1e-82, 0.0 }, // DepthPerFlow is too large
        WaterDesc{ ColumnSpace{ 1.0, 2 }, 1e-41, 1e80, 0.0 },                             // FlowPerLevel is too large, and DepthPerFlow too small
        WaterDesc{ ColumnSpace{ 1.0, 2 }, 0.01, 1e-40, 0.0 },                             // FlowPerLevel is too small, so water would never flow
        WaterDesc{ ColumnSpace{ 1.0, 2 }, 0.01, 1.0, 0.0, 1e40 },                         // Friction is too large
        WaterDesc{ ColumnSpace{ 1.0, 2 }, 0.01, 1.0, 0.0, 0.0, 1e40 });                   // RestFlow is too large
    CAPTURE(desc.StepSeconds, desc.PipeDepth);
    REQUIRE(fudo::water::IsFlowStable(desc, EarthGravity));

    const auto result = Water::Create(desc, EarthGravity);
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
}

TEST_CASE("Water stays calm up to the longest step that is allowed", "[water]")
{
    const double damping = GENERATE(0.0, 2.0, 100.0);
    const double friction = GENERATE(0.0, RiverFriction, 1.0);
    CAPTURE(damping, friction);
    WaterDesc desc = ValidDesc;
    desc.FlowDamping = damping;
    desc.BottomFriction = friction;
    // The longest step that passes, found by halving the range
    double valid = 0.001;
    double invalid = 1.0;
    for (int32_t i = 0; i < 40; ++i)
    {
        const double middle = (valid + invalid) / 2.0;
        desc.StepSeconds = middle;
        (Validate(desc, EarthGravity).IsSuccess() ? valid : invalid) = middle;
    }
    desc.StepSeconds = valid;

    // Small waves of the shortest length, like a chessboard, which grow first
    Water water = MakeArea(desc, FlatGround);
    constexpr float WaveHeight = 0.01f;
    ForEachColumnInBox(
        Area, [&](const ColumnCoord& column) { Add(water, column, ((column.X + column.Y) % 2 == 0) ? 1.0f + WaveHeight : 1.0f - WaveHeight); });
    // Near the limit, waves of different lengths add up to about 40 times WaveHeight from top to bottom, and stay there.
    // With a step over the limit, they grow until the water splits into dry and deep columns, over 200 times WaveHeight.
    constexpr float MaxRange = 80.0f * WaveHeight;
    for (int32_t i = 0; i < 2000; ++i)
    {
        water.Step();
        const std::vector<float> depths = GetDepths(water);
        const auto [lowest, highest] = std::minmax_element(depths.begin(), depths.end());
        REQUIRE(*highest - *lowest < MaxRange);
    }
}

TEST_CASE("Water spreads until its level is flat", "[water]")
{
    Water water = MakeArea(ValidDesc, FlatGround);
    Add(water, ColumnCoord{ -5, 3 }, 256.0f);
    RunSteps(water, 3000);

    for (const float depth : GetDepths(water))
    {
        CHECK(depth == Approx(1.0f).margin(0.001)); // 256 m^3 over 16 x 16 columns of 1 m^2
    }
}

TEST_CASE("The amount of water does not change and no depth is below 0", "[water]")
{
    WaterDesc desc = ValidDesc;
    desc.BottomFriction = GENERATE(0.0, RiverFriction);
    CAPTURE(desc.BottomFriction);
    Water water = MakeArea(desc, RoughGround);
    Add(water, ColumnCoord{ -7, -7 }, 100.0f);
    Add(water, ColumnCoord{ 0, 6 }, 50.0f);
    for (int32_t i = 0; i < 1500; ++i)
    {
        water.Step();
        const std::vector<float> depths = GetDepths(water);
        // Checked together, since one check per column and step would be slow
        REQUIRE(std::all_of(depths.begin(), depths.end(), [](float depth) { return std::isfinite(depth) && depth >= 0.0f; }));
    }
    CHECK(GetTotalDepth(water) == Approx(150.0).epsilon(VolumeTolerance));
}

TEST_CASE("Water flows down into a pit and stops at a higher ground", "[water]")
{
    Water water = MakeArea(ValidDesc, RoughGround);
    Add(water, ColumnCoord{ -7, 0 }, 10.0f);
    RunSteps(water, 3000);

    CHECK(water.GetDepth(ColumnCoord{ 1, 0 }) > 0.1f);
    const ColumnBox wallAndBehind{ ColumnCoord{ 5, AreaFirst }, ColumnCoord{ AreaLast, AreaLast } };
    ForEachColumnInBox(wallAndBehind, [&](const ColumnCoord& column) {
        CAPTURE(column);
        CHECK(water.GetDepth(column) == 0.0f);
    });
}

TEST_CASE("Water flows over a ground lower than its level", "[water]")
{
    const auto lowWall = [](const ColumnCoord& column) { return column.X == 0 ? 1.0f : 0.0f; };
    Water water = MakeArea(ValidDesc, lowWall);
    Add(water, ColumnCoord{ -4, 0 }, 512.0f);
    RunSteps(water, 3000);
    CHECK(water.GetDepth(ColumnCoord{ 4, 0 }) > 1.0f);
    CHECK(water.GetDepth(ColumnCoord{ 0, 0 }) == Approx(water.GetDepth(ColumnCoord{ 4, 0 }) - 1.0f).margin(0.001));
}

TEST_CASE("The result does not depend on how the area is divided into chunks", "[water]")
{
    const double friction = GENERATE(0.0, RiverFriction);
    CAPTURE(friction);
    const auto run = [friction](int32_t chunkShift, bool reverseChunks) {
        WaterDesc desc = ValidDesc;
        desc.Space.ChunkShift = chunkShift;
        desc.BottomFriction = friction;
        Water water = MakeArea(desc, RoughGround, reverseChunks);
        Add(water, ColumnCoord{ -1, -1 }, 40.0f);
        Add(water, ColumnCoord{ 4, 7 }, 10.0f);
        RunSteps(water, 300);
        return GetDepths(water);
    };
    // Exactly the same, also for the order the chunks were created in
    const std::vector<float> expected = run(3, false);
    CHECK(run(3, false) == expected);
    CHECK(run(3, true) == expected);
    CHECK(run(0, false) == expected);
    CHECK(run(1, true) == expected);
    CHECK(run(2, false) == expected);
}

TEST_CASE("Water that runs over dry ground and drains away does not depend on the chunks", "[water]")
{
    // The dry chunks are left out of the step, and become wet and dry again as the water passes.
    // Which ones those are depends on the size of the chunks, but it must change nothing.
    const double friction = GENERATE(0.0, RiverFriction);
    const bool isTowardPositive = GENERATE(true, false);
    CAPTURE(friction, isTowardPositive);
    const auto slope = [isTowardPositive](const ColumnCoord& column) {
        const int32_t distance = isTowardPositive ? column.X - AreaFirst : AreaLast - column.X;
        return static_cast<float>(-distance) * 0.5f;
    };
    const auto run = [&](int32_t chunkShift) {
        WaterDesc desc = ValidDesc;
        desc.Space.ChunkShift = chunkShift;
        desc.BottomFriction = friction;
        Water water = MakeArea(desc, slope);
        const double end = isTowardPositive ? AreaLast : AreaFirst;
        REQUIRE(water.Enqueue(SetWaterDrainCommand{ 0, WorldPos{ end + 0.25, -8.0, 0.0 }, WorldPos{ end + 0.75, 8.0, 0.0 } }).IsSuccess());
        // Enough for all the water to run out where nothing slows it. With friction, a thin film stays
        constexpr int32_t StepsPerPour = 200;
        std::vector<float> values;
        for (int32_t pour = 0; pour < 2; ++pour)
        {
            Add(water, ColumnCoord{ isTowardPositive ? AreaFirst : AreaLast, 2 }, 5.0f);
            for (int32_t i = 0; i < StepsPerPour; ++i)
            {
                water.Step();
                const std::vector<float> depths = GetDepths(water);
                values.insert(values.end(), depths.begin(), depths.end());
                for (const WaterVelocity& velocity : GetVelocities(water))
                {
                    values.insert(values.end(), { velocity.X, velocity.Y });
                }
            }
            if (friction == 0.0)
            {
                REQUIRE(GetTotalDepth(water) == 0.0);
            }
        }
        return values;
    };
    const std::vector<float> expected = run(3);
    // Not CHECK(run(...) == expected), which would print every value
    for (const int32_t chunkShift : { 0, 1, 2 })
    {
        CAPTURE(chunkShift);
        CHECK(std::ranges::equal(run(chunkShift), expected));
    }
}

TEST_CASE("Friction gives a river on a slope the depth of its flow, whatever the pipes are", "[water]")
{
    // 0.5 m^3/s for each meter of width, down a slope of 1 % into a drain
    constexpr double Slope = 0.01;
    constexpr double FlowPerWidth = 0.5;
    constexpr int32_t ChunkCount = 16;
    WaterDesc desc = ValidDesc;
    desc.FlowDamping = 0.0;
    desc.BottomFriction = RiverFriction;
    desc.PipeDepth = GENERATE(0.5, 2.0);
    CAPTURE(desc.PipeDepth);
    Water water = MakeWater(desc);
    const int32_t chunkSize = GetChunkSizeInCells(desc.Space);
    for (int32_t x = 0; x < ChunkCount; ++x)
    {
        const std::vector<float> ground =
            MakeGround(desc.Space, ColumnChunkCoord{ x, 0 }, [Slope](const ColumnCoord& column) { return static_cast<float>(-Slope * column.X); });
        REQUIRE(water.CreateChunk(ColumnChunkCoord{ x, 0 }, ground).IsSuccess());
    }
    const double width = chunkSize;
    const double length = ChunkCount * chunkSize;
    REQUIRE(
        water.Enqueue(SetWaterSourceCommand{ 1, WorldPos{ 0.0, 0.0, 0.0 }, WorldPos{ 1.0, width, 0.0 }, static_cast<float>(FlowPerWidth * width) })
            .IsSuccess());
    REQUIRE(water.Enqueue(SetWaterDrainCommand{ 1, WorldPos{ length - 1.0, 0.0, 0.0 }, WorldPos{ length, width, 0.0 } }).IsSuccess());
    RunSteps(water, 9000);

    // Where the friction is as strong as the slope
    const double expected = std::cbrt(RiverFriction * FlowPerWidth * FlowPerWidth / (EarthGravity * Slope));
    CHECK(water.GetDepth(ColumnCoord{ ChunkCount * chunkSize / 4, 1 }) == Approx(expected).epsilon(0.02));
    CHECK(water.GetDepth(ColumnCoord{ ChunkCount * chunkSize / 2, 1 }) == Approx(expected).epsilon(0.02));
}

TEST_CASE("Water flows into a chunk that is added later", "[water]")
{
    Water water = MakeWater(ValidDesc);
    const std::vector<float> ground(static_cast<std::size_t>(GetCellsPerChunk(ValidDesc.Space)), 0.0f);
    REQUIRE(water.CreateChunk(ColumnChunkCoord{ 0, 0 }, ground).IsSuccess());
    Add(water, ColumnCoord{ 0, 0 }, 16.0f);
    RunSteps(water, 1000);
    CHECK(water.GetDepth(ColumnCoord{ -1, 0 }) == 0.0f);

    REQUIRE(water.CreateChunk(ColumnChunkCoord{ -1, 0 }, ground).IsSuccess());
    RunSteps(water, 2000);
    CHECK(water.GetDepth(ColumnCoord{ -1, 0 }) == Approx(0.5f).margin(0.001));
    CHECK(water.GetDepth(ColumnCoord{ 3, 3 }) == Approx(0.5f).margin(0.001));
}

TEST_CASE("Water flows into ground that is dug out", "[water]")
{
    const ColumnSpace space = ValidDesc.Space;
    const auto wall = [](const ColumnCoord& column) { return column.X >= 0 && column.X < 4 ? 5.0f : 0.0f; };
    Water water = MakeArea(ValidDesc, wall);
    Add(water, ColumnCoord{ -4, 0 }, 128.0f);
    RunSteps(water, 2000);
    REQUIRE(water.GetDepth(ColumnCoord{ 5, 1 }) == 0.0f);

    // Open the wall in one chunk
    const ColumnChunkCoord dug{ 0, 0 };
    const std::vector<float> ground = MakeGround(space, dug, FlatGround);
    REQUIRE(water.SetGroundHeights(dug, ground).IsSuccess());
    RunSteps(water, 2000);
    CHECK(water.GetDepth(ColumnCoord{ 5, 1 }) > 0.1f);
    CHECK(GetTotalDepth(water) == Approx(128.0).epsilon(VolumeTolerance));
}

TEST_CASE("Added water appears at the next step", "[water]")
{
    WaterDesc desc = ValidDesc;
    desc.Space = ColumnSpace{ 2.0, 0 }; // One column of 4 m^2, so nothing can flow away
    Water water = MakeWater(desc);
    const float ground[] = { 10.0f };
    REQUIRE(water.CreateChunk(ColumnChunkCoord{ 0, 0 }, ground).IsSuccess());

    REQUIRE(water.Enqueue(AddWaterCommand{ WorldPos{ 0.5, 1.5, -100.0 }, 2.0f }).IsSuccess());
    CHECK(water.GetDepth(ColumnCoord{ 0, 0 }) == 0.0f);
    water.Step();
    CHECK(water.GetDepth(ColumnCoord{ 0, 0 }) == 0.5f);
    water.Step();
    CHECK(water.GetDepth(ColumnCoord{ 0, 0 }) == 0.5f);

    CHECK(water.IsUnderwater(WorldPos{ 1.0, 1.0, 10.0 }));
    CHECK(water.IsUnderwater(WorldPos{ 1.0, 1.0, 10.4 }));
    CHECK_FALSE(water.IsUnderwater(WorldPos{ 1.0, 1.0, 10.5 }));
    CHECK_FALSE(water.IsUnderwater(WorldPos{ 1.0, 1.0, 9.9 }));  // In the ground
    CHECK_FALSE(water.IsUnderwater(WorldPos{ 3.0, 1.0, 10.1 })); // Outside the chunks
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(water.IsUnderwater(WorldPos{ nan, 1.0, 10.1 }));
    CHECK_FALSE(water.IsUnderwater(WorldPos{ 1.0, 1.0, nan }));
}

TEST_CASE("Wrong input is rejected and changes nothing", "[water]")
{
    Water water = MakeWater(ValidDesc);
    const ColumnChunkCoord chunk{ 0, 0 };
    std::vector<float> ground(static_cast<std::size_t>(GetCellsPerChunk(ValidDesc.Space)), 0.0f);

    CHECK(water.SetGroundHeights(chunk, ground).GetError().Code == ErrorCode::OutOfRange);
    CHECK(water.CreateChunk(chunk, std::span(ground).first(ground.size() - 1)).GetError().Code == ErrorCode::InvalidArgument);
    CHECK(water.CreateChunk(chunk, {}).GetError().Code == ErrorCode::InvalidArgument);
    REQUIRE(water.CreateChunk(chunk, ground).IsSuccess());
    CHECK(water.CreateChunk(chunk, ground).GetError().Code == ErrorCode::AlreadyExists);

    const float tooHigh = std::nextafter(MaxWaterGroundHeight, std::numeric_limits<float>::infinity());
    const float badHeight = GENERATE_COPY(
        tooHigh, -tooHigh, std::numeric_limits<float>::max(), std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN());
    CAPTURE(badHeight);
    ground.back() = badHeight;
    CHECK(water.CreateChunk(ColumnChunkCoord{ 1, 0 }, ground).GetError().Code == ErrorCode::InvalidArgument);
    CHECK(water.SetGroundHeights(chunk, ground).GetError().Code == ErrorCode::InvalidArgument);

    const WorldPos inside{ 0.5, 0.5, 0.0 };
    const float tooMuch = std::nextafter(MaxAddedWaterDepth, std::numeric_limits<float>::infinity()); // On a column of 1 m^2
    const float badVolume = GENERATE_COPY(
        0.0f, -1.0f, tooMuch, std::numeric_limits<float>::max(), std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN());
    CAPTURE(badVolume);
    CHECK(water.Enqueue(AddWaterCommand{ inside, badVolume }).GetError().Code == ErrorCode::InvalidArgument);
    CHECK(water.Enqueue(AddWaterCommand{ WorldPos{ -0.5, 0.5, 0.0 }, 1.0f }).GetError().Code == ErrorCode::OutOfRange);
    CHECK(water.Enqueue(AddWaterCommand{ WorldPos{ 1e300, 0.5, 0.0 }, 1.0f }).GetError().Code == ErrorCode::OutOfRange);
    water.Step();
    CHECK(water.GetDepth(ColumnCoord{ 0, 0 }) == 0.0f);
}

TEST_CASE("The largest input that is allowed does not overflow", "[water]")
{
    // Usual settings, and settings whose factors are close to the ends of their range
    const WaterDesc desc = GENERATE(
        ValidDesc, WaterDesc{ ColumnSpace{ 1048576.0, 2 }, 2.0, 5.0e9, 0.0 }, WaterDesc{ ColumnSpace{ 1048576.0, 2 }, 2.0, 5.0e9, 0.0, 1.0e8 });
    CAPTURE(desc.Space.CellSize, desc.BottomFriction);
    const auto cliffs = [](const ColumnCoord& column) { return (column.X + column.Y) % 2 == 0 ? MaxWaterGroundHeight : -MaxWaterGroundHeight; };
    Water water = MakeArea(desc, cliffs);

    // Several times on one column before a step, and only there, so that dry columns are next to the cliffs too
    const float largestVolume = static_cast<float>(MaxAddedWaterDepth * desc.Space.CellSize * desc.Space.CellSize);
    for (int32_t i = 0; i < 10; ++i)
    {
        Add(water, ColumnCoord{ 0, 0 }, largestVolume);
    }
    for (int32_t i = 0; i < 200; ++i)
    {
        water.Step();
        const std::vector<float> depths = GetDepths(water);
        REQUIRE(std::all_of(depths.begin(), depths.end(), [](float depth) { return std::isfinite(depth) && depth >= 0.0f; }));
    }
    CHECK(GetTotalDepth(water) == Approx(10.0 * MaxAddedWaterDepth).epsilon(VolumeTolerance));
}

TEST_CASE("Chunks at the ends of the range of chunk coordinates have no neighbor past them", "[water]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = 0;
    Water water = MakeWater(desc);
    const float ground[] = { 0.0f };
    const int32_t end = GENERATE(std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max());
    REQUIRE(water.CreateChunk(ColumnChunkCoord{ end, end }, ground).IsSuccess());
    Add(water, ColumnCoord{ end, end }, 1.0f);
    RunSteps(water, 10);
    CHECK(water.GetDepth(ColumnCoord{ end, end }) == 1.0f);
}

TEST_CASE("The views of every chunk give the same values as reading column by column", "[water]")
{
    Water water = MakeArea(ValidDesc, RoughGround);
    Add(water, ColumnCoord{ 0, 0 }, 10.0f);
    RunSteps(water, 5);

    int32_t wrongCount = 0;
    double depthSum = 0.0;
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        const auto depths = water.GetDepthView(i);
        const auto groundHeights = water.GetGroundHeightView(i);
        REQUIRE(depths.GetCoord() == groundHeights.GetCoord());
        for (int32_t index = 0; index < depths.GetCellCount(); ++index)
        {
            const ColumnCoord column = ChunkToCell(depths.GetSpace(), depths.GetCoord()) + IndexToLocal(depths.GetSpace(), index);
            const bool isSame = depths.GetAt(index) == water.GetDepth(column) && groundHeights.GetAt(index) == *water.TryGetGroundHeight(column);
            wrongCount += isSame ? 0 : 1;
            depthSum += static_cast<double>(depths.GetAt(index));
        }
    }
    CHECK(water.GetChunkCount() == static_cast<int32_t>(GetAreaChunks(ValidDesc.Space).size()));
    CHECK(wrongCount == 0);
    CHECK(depthSum > 0.0);
}

TEST_CASE("The velocity points the way the water flows, and is 0 where it is still or dry", "[water]")
{
    Water water = MakeArea(ValidDesc, FlatGround);
    Add(water, ColumnCoord{ 0, 0 }, 20.0f);
    RunSteps(water, 5);

    // The water spreads out from where it was added
    CHECK(GetVelocity(water, ColumnCoord{ 1, 0 }).X > 0.0f);
    CHECK(GetVelocity(water, ColumnCoord{ -1, 0 }).X < 0.0f);
    CHECK(GetVelocity(water, ColumnCoord{ 0, 1 }).Y > 0.0f);
    CHECK(GetVelocity(water, ColumnCoord{ 0, -1 }).Y < 0.0f);

    // Not reached yet
    const WaterVelocity far = GetVelocity(water, ColumnCoord{ AreaLast, AreaLast });
    CHECK(far.X == 0.0f);
    CHECK(far.Y == 0.0f);

    // Calm after a long time
    RunSteps(water, 3000);
    int32_t movingCount = 0;
    for (const WaterVelocity& velocity : GetVelocities(water))
    {
        constexpr float StillSpeed = 1.0e-4f;
        movingCount += std::abs(velocity.X) > StillSpeed || std::abs(velocity.Y) > StillSpeed ? 1 : 0;
    }
    CHECK(movingCount == 0);
}

TEST_CASE("The velocity does not depend on how the area is divided into chunks", "[water]")
{
    const auto run = [](int32_t chunkShift) {
        WaterDesc desc = ValidDesc;
        desc.Space.ChunkShift = chunkShift;
        Water water = MakeArea(desc, RoughGround);
        Add(water, ColumnCoord{ -1, -1 }, 40.0f);
        RunSteps(water, 30);
        std::vector<float> components;
        for (const WaterVelocity& velocity : GetVelocities(water))
        {
            components.push_back(velocity.X);
            components.push_back(velocity.Y);
        }
        return components;
    };
    const std::vector<float> expected = run(3);
    CHECK(run(0) == expected);
    CHECK(run(1) == expected);
    CHECK(run(2) == expected);
}

TEST_CASE("The surface at the center of a column is the water of that column", "[water]")
{
    Water water = MakeArea(ValidDesc, RoughGround);
    Add(water, ColumnCoord{ -4, 0 }, 6.0f);
    RunSteps(water, 20);

    const double size = ValidDesc.Space.CellSize;
    for (const ColumnCoord column : { ColumnCoord{ -4, 0 }, ColumnCoord{ -3, 1 }, ColumnCoord{ 0, -1 }, ColumnCoord{ 6, 6 } })
    {
        CAPTURE(column.X, column.Y);
        const std::optional<WaterSurface> surface = water.FindSurface(WorldPos{ (column.X + 0.5) * size, (column.Y + 0.5) * size, 0.0 });
        REQUIRE(surface.has_value());
        const float depth = water.GetDepth(column);
        CHECK(surface->Depth == Approx(depth));
        const WaterVelocity velocity = GetVelocity(water, column);
        CHECK(surface->Velocity.X == Approx(velocity.X).margin(1e-6));
        CHECK(surface->Velocity.Y == Approx(velocity.Y).margin(1e-6));
        CHECK(surface->Level == Approx(*water.TryGetGroundHeight(column) + depth));
    }
}

TEST_CASE("The surface between columns is blended from them", "[water]")
{
    // A dry slope down along X: the level is the blend of the ground
    Water water = MakeArea(ValidDesc, RoughGround);
    const double size = ValidDesc.Space.CellSize;
    const std::optional<WaterSurface> between = water.FindSurface(WorldPos{ -3.0 * size, 0.5 * size, 100.0 });
    REQUIRE(between.has_value());
    CHECK(between->Level == Approx((RoughGround(ColumnCoord{ -4, 0 }) + RoughGround(ColumnCoord{ -3, 0 })) / 2.0f));
    CHECK(between->Depth == 0.0f);
}

TEST_CASE("The surface reaches the outer edge of the water, and not past it", "[water]")
{
    Water water = MakeArea(ValidDesc, FlatGround);
    Add(water, ColumnCoord{ AreaLast, AreaLast }, 1.0f);
    water.Step();

    // In the outer half of the last column, only the columns of the area are blended
    const double size = ValidDesc.Space.CellSize;
    const double outerHalf = (AreaLast + 0.9) * size;
    const std::optional<WaterSurface> edge = water.FindSurface(WorldPos{ outerHalf, outerHalf, 0.0 });
    REQUIRE(edge.has_value());
    CHECK(edge->Depth == Approx(water.GetDepth(ColumnCoord{ AreaLast, AreaLast })));

    const double past = (AreaLast + 1.1) * size;
    CHECK_FALSE(water.FindSurface(WorldPos{ past, 0.0, 0.0 }).has_value());
    CHECK_FALSE(water.FindSurface(WorldPos{ std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0 }).has_value());
}

namespace
{
/** The world box of the columns from first to last (the heights are not used). */
std::pair<WorldPos, WorldPos> GetColumnsBox(const Water& water, const ColumnCoord& first, const ColumnCoord& last)
{
    const double size = water.GetSpace().CellSize;
    return std::pair{
        WorldPos{ first.X * size, first.Y * size, 0.0 },
        WorldPos{ (last.X + 1) * size, (last.Y + 1) * size, 0.0 },
    };
}

SetWaterSourceCommand MakeSource(const Water& water, uint32_t id, const ColumnCoord& first, const ColumnCoord& last, float volumePerSecond)
{
    const auto [min, max] = GetColumnsBox(water, first, last);
    return SetWaterSourceCommand{ id, min, max, volumePerSecond };
}

SetWaterDrainCommand MakeDrain(const Water& water, uint32_t id, const ColumnCoord& first, const ColumnCoord& last)
{
    const auto [min, max] = GetColumnsBox(water, first, last);
    return SetWaterDrainCommand{ id, min, max };
}
} // namespace

TEST_CASE("Enqueue rejects a source or a drain with a broken box or volume", "[water]")
{
    Water water = MakeArea(ValidDesc, FlatGround);
    const ColumnCoord inside{ 0, 0 };
    const ColumnCoord outside{ AreaLast + 1, 0 };

    CHECK(water.Enqueue(MakeSource(water, 1, inside, outside, 1.0f)).GetError().Code == ErrorCode::OutOfRange);
    CHECK(water.Enqueue(MakeDrain(water, 1, inside, outside)).GetError().Code == ErrorCode::OutOfRange);
    // Thinner than a column, so no column center is inside
    const WorldPos thinMin{ 0.1, 0.1, 0.0 };
    const WorldPos thinMax{ 0.4, 0.4, 0.0 };
    CHECK(water.Enqueue(SetWaterSourceCommand{ 1, thinMin, thinMax, 1.0f }).GetError().Code == ErrorCode::InvalidArgument);
    CHECK(water.Enqueue(SetWaterDrainCommand{ 1, thinMin, thinMax }).GetError().Code == ErrorCode::InvalidArgument);

    // The bottom above the top
    const WorldPos highMin{ 0.0, 0.0, 1.0 };
    const WorldPos lowMax{ 1.0, 1.0, 0.0 };
    CHECK(water.Enqueue(SetWaterSourceCommand{ 1, highMin, lowMax, 1.0f }).GetError().Code == ErrorCode::InvalidArgument);
    CHECK(water.Enqueue(SetWaterDrainCommand{ 1, highMin, lowMax }).GetError().Code == ErrorCode::InvalidArgument);
    const WorldPos nanMin{ 0.0, 0.0, std::numeric_limits<double>::quiet_NaN() };
    CHECK(water.Enqueue(SetWaterDrainCommand{ 1, nanMin, lowMax }).GetError().Code == ErrorCode::InvalidArgument);

    const float volume = GENERATE(0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity());
    CAPTURE(volume);
    CHECK(water.Enqueue(MakeSource(water, 1, inside, inside, volume)).GetError().Code == ErrorCode::InvalidArgument);

    // Nothing to check for the commands that remove, even for an Id that was never placed
    CHECK(water.Enqueue(RemoveWaterSourceCommand{ 7 }).IsSuccess());
    CHECK(water.Enqueue(RemoveWaterDrainCommand{ 7 }).IsSuccess());
}

TEST_CASE("A source adds its volume at every step until it is removed", "[water]")
{
    Water water = MakeArea(ValidDesc, FlatGround);
    constexpr float VolumePerSecond = 2.0f;
    constexpr int32_t StepCount = 30;
    REQUIRE(water.Enqueue(MakeSource(water, 1, ColumnCoord{ -1, -1 }, ColumnCoord{ 0, 0 }, VolumePerSecond)).IsSuccess());
    RunSteps(water, StepCount);
    // 1 m columns, so the depths add up to the volume
    const double added = VolumePerSecond * StepSeconds * StepCount;
    CHECK(GetTotalDepth(water) == Approx(added).epsilon(VolumeTolerance));

    REQUIRE(water.Enqueue(RemoveWaterSourceCommand{ 1 }).IsSuccess());
    RunSteps(water, StepCount);
    CHECK(GetTotalDepth(water) == Approx(added).epsilon(VolumeTolerance));
}

TEST_CASE("A source with the Id of one placed replaces it", "[water]")
{
    Water water = MakeArea(ValidDesc, FlatGround);
    REQUIRE(water.Enqueue(MakeSource(water, 1, ColumnCoord{ 0, 0 }, ColumnCoord{ 0, 0 }, 1.0f)).IsSuccess());
    REQUIRE(water.Enqueue(MakeSource(water, 1, ColumnCoord{ 3, 3 }, ColumnCoord{ 3, 3 }, 3.0f)).IsSuccess());
    water.Step();
    CHECK(GetTotalDepth(water) == Approx(3.0f * StepSeconds).epsilon(VolumeTolerance));
}

TEST_CASE("A drain removes all the water that reaches it", "[water]")
{
    Water water = MakeArea(ValidDesc, FlatGround);
    // A row of columns along one side
    REQUIRE(water.Enqueue(MakeDrain(water, 1, ColumnCoord{ AreaLast, AreaFirst }, ColumnCoord{ AreaLast, AreaLast })).IsSuccess());
    Add(water, ColumnCoord{ 0, 0 }, 4.0f);
    water.Step();
    const double afterFirstStep = GetTotalDepth(water);
    CHECK(afterFirstStep == Approx(4.0).epsilon(VolumeTolerance));

    // The water spreads to the drain, which keeps emptying its columns
    constexpr int32_t StepCount = 600;
    RunSteps(water, StepCount);
    CHECK(GetTotalDepth(water) < afterFirstStep * 0.5);

    REQUIRE(water.Enqueue(RemoveWaterDrainCommand{ 1 }).IsSuccess());
    water.Step();
    const double afterRemoved = GetTotalDepth(water);
    RunSteps(water, StepCount);
    CHECK(GetTotalDepth(water) == Approx(afterRemoved).epsilon(VolumeTolerance));
}

TEST_CASE("A drain wins where it overlaps a source", "[water]")
{
    Water water = MakeArea(ValidDesc, FlatGround);
    const ColumnCoord column{ 2, 2 };
    REQUIRE(water.Enqueue(MakeSource(water, 1, column, column, 5.0f)).IsSuccess());
    REQUIRE(water.Enqueue(MakeDrain(water, 1, column, column)).IsSuccess());
    RunSteps(water, 10);
    CHECK(GetTotalDepth(water) == 0.0);
}

TEST_CASE("Overlapping sources give the same water whatever order they were placed in", "[water]")
{
    const auto run = [](bool reversed) {
        Water water = MakeArea(ValidDesc, RoughGround);
        const SetWaterSourceCommand first = MakeSource(water, 1, ColumnCoord{ -3, -3 }, ColumnCoord{ 1, 0 }, 0.7f);
        const SetWaterSourceCommand second = MakeSource(water, 2, ColumnCoord{ -1, -2 }, ColumnCoord{ 2, 2 }, 1.3f);
        REQUIRE(water.Enqueue(reversed ? second : first).IsSuccess());
        REQUIRE(water.Enqueue(reversed ? first : second).IsSuccess());
        RunSteps(water, 60);
        return GetDepths(water);
    };
    CHECK(run(false) == run(true));
}

namespace
{
/** Whether the last step left out every chunk. */
bool IsAllResting(const Water& water)
{
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        if (water.GetChunkRevision(i) == water.GetRevision())
        {
            return false;
        }
    }
    return true;
}

/** The largest difference between the depths of a column in two waters (m). */
float GetLargestDifference(const Water& water, const Water& other)
{
    const std::vector<float> depths = GetDepths(water);
    const std::vector<float> otherDepths = GetDepths(other);
    float largest = 0.0f;
    for (std::size_t i = 0; i < depths.size(); ++i)
    {
        largest = std::max(largest, std::abs(depths[i] - otherDepths[i]));
    }
    return largest;
}

/** Water of 0.5 m that calmed down. */
Water MakeCalmWater(double restFlow)
{
    WaterDesc desc = ValidDesc;
    desc.RestFlow = restFlow;
    Water water = MakeArea(desc, FlatGround);
    Add(water, ColumnCoord{ -3, 2 }, 128.0f);
    RunSteps(water, 3000);
    return water;
}
} // namespace

TEST_CASE("Still water comes to rest", "[water][rest]")
{
    Water water = MakeCalmWater(TypicalRestFlow);
    CHECK(IsAllResting(water));
    CHECK(GetLargestDifference(water, MakeCalmWater(0.0)) < 1e-4f);
    CHECK(GetTotalDepth(water) == Approx(128.0).epsilon(VolumeTolerance));
    for (const WaterVelocity& velocity : GetVelocities(water))
    {
        REQUIRE(velocity.X == 0.0f);
        REQUIRE(velocity.Y == 0.0f);
    }

    const std::vector<float> depths = GetDepths(water);
    RunSteps(water, 1000);
    CHECK(IsAllResting(water));
    CHECK(GetDepths(water) == depths);
}

TEST_CASE("Water never rests without a RestFlow", "[water][rest]")
{
    CHECK_FALSE(IsAllResting(MakeCalmWater(0.0)));
}

TEST_CASE("Water that rests moves again like water that never rested", "[water][rest]")
{
    Water resting = MakeCalmWater(TypicalRestFlow);
    Water reference = MakeCalmWater(0.0);
    REQUIRE(IsAllResting(resting));

    // At each corner, so the waves reach the chunks from every side
    const ColumnCoord corner{ GENERATE(AreaFirst, AreaLast), GENERATE(AreaFirst, AreaLast) };
    const int32_t change = GENERATE(0, 1, 2, 3);
    CAPTURE(corner, change);
    for (Water* water : { &resting, &reference })
    {
        if (change == 0)
        {
            Add(*water, corner, 10.0f);
        }
        else if (change == 1)
        {
            REQUIRE(water->Enqueue(MakeSource(*water, 1, corner, corner, 5.0f)).IsSuccess());
        }
        else if (change == 2)
        {
            REQUIRE(water->Enqueue(MakeDrain(*water, 1, corner, corner)).IsSuccess());
        }
        else
        {
            const auto groundAt = [&corner](const ColumnCoord& column) { return column == corner ? -3.0f : 0.0f; };
            const ColumnChunkCoord chunk = CellToChunk(ValidDesc.Space, corner);
            REQUIRE(water->SetGroundHeights(chunk, MakeGround(ValidDesc.Space, chunk, groundAt)).IsSuccess());
        }
    }
    for (int32_t i = 0; i < 300; ++i)
    {
        resting.Step();
        reference.Step();
        CAPTURE(i);
        REQUIRE(GetLargestDifference(resting, reference) < 1e-3f);
    }
}

TEST_CASE("Water that rests flows into a dry chunk that is dug out next to it", "[water][rest]")
{
    WaterDesc desc = ValidDesc;
    desc.RestFlow = TypicalRestFlow;
    // Dry ground in the chunks along one side of the water, before or after them
    const bool isDryAfter = GENERATE(false, true);
    CAPTURE(isDryAfter);
    const auto isDry = [isDryAfter](const ColumnCoord& column) { return isDryAfter ? column.X >= 4 : column.X < -4; };
    Water water = MakeArea(desc, [&isDry](const ColumnCoord& column) { return isDry(column) ? 2.0f : 0.0f; });
    // Flat from the start, so no wave leaves water on the dry ground
    ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        if (!isDry(column))
        {
            Add(water, column, 0.5f);
        }
    });
    RunSteps(water, 60);
    REQUIRE(IsAllResting(water));

    const ColumnCoord dug{ isDryAfter ? 4 : -5, 0 };
    const auto groundAt = [&](const ColumnCoord& column) { return isDry(column) && !(column == dug) ? 2.0f : 0.0f; };
    const ColumnChunkCoord chunk = CellToChunk(desc.Space, dug);
    REQUIRE(water.SetGroundHeights(chunk, MakeGround(desc.Space, chunk, groundAt)).IsSuccess());
    RunSteps(water, 3000);
    CHECK(water.GetDepth(dug) == Approx(96.0 / 193.0).margin(0.001)); // 12 x 16 columns and the one dug out
    CHECK(GetTotalDepth(water) == Approx(96.0).epsilon(VolumeTolerance));
}

TEST_CASE("Water moves before it can rest, also with very long steps", "[water][rest]")
{
    WaterDesc desc{ ColumnSpace{ 16.0, 2 }, GENERATE(1.0, 2.0), 0.1, 0.0 };
    desc.RestFlow = TypicalRestFlow;
    CAPTURE(desc.StepSeconds);
    Water water = MakeArea(desc, FlatGround);
    Add(water, ColumnCoord{ 0, 0 }, 40.0f);
    water.Step();
    CHECK(water.GetDepth(ColumnCoord{ 1, 0 }) > 0.0f);
}

TEST_CASE("The revisions go up when water that rests is drained away at once", "[water][rest]")
{
    Water water = MakeCalmWater(TypicalRestFlow);
    REQUIRE(IsAllResting(water));
    REQUIRE(water.Enqueue(MakeDrain(water, 1, Area.Min, Area.Max)).IsSuccess());
    water.Step();
    CHECK(GetTotalDepth(water) == 0.0);
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        CHECK(water.GetChunkRevision(i) == water.GetRevision());
    }

    // The drain has nothing more to take, so nothing changes
    RunSteps(water, 2);
    CHECK(IsAllResting(water));
}

TEST_CASE("Water from a source slower than the RestFlow still spreads over water that rests", "[water][rest]")
{
    // Through the four sides of the column of the source, each flow stays below it
    constexpr double RestFlow = 1e-3;
    constexpr float VolumePerSecond = 2e-3f;
    Water water = MakeCalmWater(RestFlow);
    REQUIRE(IsAllResting(water));
    REQUIRE(water.Enqueue(MakeSource(water, 1, ColumnCoord{ -7, -7 }, ColumnCoord{ -7, -7 }, VolumePerSecond)).IsSuccess());
    constexpr int32_t StepCount = 18000;
    RunSteps(water, StepCount);

    const std::vector<float> depths = GetDepths(water);
    const auto [lowest, highest] = std::ranges::minmax_element(depths);
    INFO("lowest " << *lowest << " highest " << *highest);
    CHECK(*highest - *lowest < 0.002f);
    CHECK(GetTotalDepth(water) == Approx(128.0 + VolumePerSecond * StepSeconds * StepCount).epsilon(VolumeTolerance));
}
