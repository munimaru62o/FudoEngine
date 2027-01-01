// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <random>
#include <ranges>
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
#include "fudo/core/space/FaceStep.h"
#include "fudo/water/LowerWaterSurfaceColumn.h"
#include "fudo/water/Water.h"
#include "fudo/water/WaterCommand.h"
#include "fudo/water/WaterLayer.h"
#include "fudo/water/Waterfall.h"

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
using fudo::water::GetLowerWaterSurfaceSize;
using fudo::water::HeightRange;
using fudo::water::LowerWaterLayer;
using fudo::water::LowerWaterSurfaceBorder;
using fudo::water::LowerWaterSurfaceColumn;
using fudo::water::LowerWaterSurfaceWallColumns;
using fudo::water::MaxWaterGroundHeight;
using fudo::water::RemoveWaterDrainCommand;
using fudo::water::SetWaterDrainCommand;
using fudo::water::SetWaterSourceCommand;
using fudo::water::Water;
using fudo::water::WaterDesc;
using fudo::water::Waterfall;
using fudo::water::WaterLayer;
using fudo::water::WaterSurface;
using fudo::water::WaterVelocity;

namespace
{
/** 1 m columns, 4 per chunk side. */
constexpr WaterDesc ValidDesc{ ColumnSpace{ 1.0, 2 }, 1.0 / 30.0, 1.0, 0.5 };

/** Typical for a river. */
constexpr double RiverFriction = 0.013;

/** The test area: columns from -8 to 7 on each axis. It has the same columns for every ChunkShift up to 3. */
constexpr int32_t AreaFirst = -8;
constexpr int32_t AreaLast = 7;
constexpr ColumnBox Area{ ColumnCoord{ AreaFirst, AreaFirst }, ColumnCoord{ AreaLast, AreaLast } };

/** The rounding errors of float depths, as a part of the total. */
constexpr double VolumeTolerance = 1e-4;

/**
 * @struct Gap
 * @brief The floor and the ceiling of a lower layer (m).
 */
struct Gap
{
    float Floor;
    float Ceiling;
};

/**
 * @struct Column
 * @brief The ground height of a column, and its lower layers from the highest to the lowest.
 */
struct Column
{
    float GroundHeight = 0.0f;
    std::vector<Gap> LowerGaps;
};

using Scene = std::function<Column(const ColumnCoord&)>;

/**
 * @struct ChunkGround
 * @brief The arguments of Water::CreateChunk and Water::SetGroundHeights for one chunk of a scene.
 */
struct ChunkGround
{
    std::vector<float> GroundHeights;
    std::vector<LowerWaterLayer> LowerLayers;
};

ChunkGround GetGround(const ColumnSpace& space, const ColumnChunkCoord& chunk, const Scene& scene)
{
    ChunkGround ground;
    for (int32_t i = 0; i < GetCellsPerChunk(space); ++i)
    {
        const Column column = scene(ChunkToCell(space, chunk) + IndexToLocal(space, i));
        ground.GroundHeights.push_back(column.GroundHeight);
        for (const Gap& gap : column.LowerGaps)
        {
            ground.LowerLayers.push_back(LowerWaterLayer{ i, gap.Floor, gap.Ceiling });
        }
    }
    return ground;
}

void CreateChunk(Water& water, const ColumnChunkCoord& chunk, const Scene& scene)
{
    const ChunkGround ground = GetGround(water.GetSpace(), chunk, scene);
    REQUIRE(water.CreateChunk(chunk, ground.GroundHeights, ground.LowerLayers).IsSuccess());
}

/** Gives every chunk of the water the ground of a scene. */
void ChangeGround(Water& water, const Scene& scene)
{
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        const ColumnChunkCoord chunk = water.GetGroundHeightView(i).GetCoord();
        const ChunkGround ground = GetGround(water.GetSpace(), chunk, scene);
        REQUIRE(water.SetGroundHeights(chunk, ground.GroundHeights, ground.LowerLayers).IsSuccess());
    }
}

Water MakeWater(const WaterDesc& desc)
{
    Result<Water> water = Water::Create(desc, EarthGravity);
    REQUIRE(water.HasValue());
    return std::move(*water);
}

/** Water over the test area. */
Water MakeArea(const WaterDesc& desc, const Scene& scene, bool reverseChunks = false)
{
    Water water = MakeWater(desc);
    std::vector<ColumnChunkCoord> chunks;
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        const ColumnChunkCoord chunk = CellToChunk(desc.Space, column);
        if (ChunkToCell(desc.Space, chunk) == column)
        {
            chunks.push_back(chunk);
        }
    });
    if (reverseChunks)
    {
        std::ranges::reverse(chunks);
    }
    for (const ColumnChunkCoord& chunk : chunks)
    {
        CreateChunk(water, chunk, scene);
    }
    return water;
}

/** Adds water to the layer of a column at a height. */
void Add(Water& water, const ColumnCoord& column, double height, float volume)
{
    REQUIRE(water.Enqueue(AddWaterCommand{ WorldPos{ column.X + 0.5, column.Y + 0.5, height }, volume }).IsSuccess());
}

/** The layers of a column, from the highest to the lowest. */
std::vector<WaterLayer> GetLayers(const Water& water, const ColumnCoord& column)
{
    std::vector<WaterLayer> layers;
    water.ForEachLayer(column, [&layers](const WaterLayer& layer) { layers.push_back(layer); });
    return layers;
}

/** The depth of every layer of the test area, always in the same order. */
std::vector<float> GetDepths(const Water& water)
{
    std::vector<float> depths;
    fudo::core::ForEachColumnInBox(
        Area, [&](const ColumnCoord& column) { water.ForEachLayer(column, [&depths](const WaterLayer& layer) { depths.push_back(layer.Depth); }); });
    return depths;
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

/** The level of the water in a layer. */
float GetLevel(const WaterLayer& layer)
{
    return layer.Floor + layer.Depth;
}

/** A bridge over the whole area along Y, from X 0 to 1: its deck is at 4 m, and there are 3 m under it. */
Column Bridge(const ColumnCoord& column)
{
    return column.X == 0 || column.X == 1 ? Column{ 4.0f, { Gap{ 0.0f, 3.0f } } } : Column{};
}

/** Two basins with a wall between them, and a tunnel that goes down under the wall and up again. */
Column Siphon(const ColumnCoord& column)
{
    if (column.X == -2 || column.X == 2)
    {
        return Column{ -3.0f, {} };
    }
    return column.X > -2 && column.X < 2 ? Column{ 20.0f, { Gap{ -3.0f, -2.0f } } } : Column{};
}

/** Up to three lower layers in each column, at random heights. The same for the same column. */
Column RandomLayers(const ColumnCoord& column)
{
    std::mt19937 random(static_cast<uint32_t>((column.X - AreaFirst) * 100 + column.Y - AreaFirst));
    // Taken from the generator directly, since the standard distributions differ between libraries
    const auto getRandom = [&random](uint32_t count) { return static_cast<float>(random() % count); };
    Column result{ getRandom(3), {} };
    float top = result.GroundHeight;
    for (float i = getRandom(4); i > 0.0f; i -= 1.0f)
    {
        const float ceiling = top - 1.0f - getRandom(2);
        const float floor = ceiling - 1.0f - getRandom(3);
        result.LowerGaps.push_back(Gap{ floor, ceiling });
        top = floor;
    }
    return result;
}
/** The waterfalls of all chunks. */
std::vector<Waterfall> GetWaterfalls(const Water& water, float minDrop)
{
    std::vector<Waterfall> waterfalls;
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        water.ForEachWaterfall(i, minDrop, [&waterfalls](const Waterfall& waterfall) { waterfalls.push_back(waterfall); });
    }
    return waterfalls;
}
} // namespace

TEST_CASE("Water flows under a bridge and leaves its deck dry", "[water][layers]")
{
    Water water = MakeArea(ValidDesc, Bridge);
    Add(water, ColumnCoord{ -6, 0 }, 0.0, 256.0f);
    RunSteps(water, 3000);

    CHECK(water.GetDepth(ColumnCoord{ -8, 0 }) == Approx(1.0f).margin(0.001)); // 256 m^3 over 16 x 16 columns of 1 m^2
    CHECK(water.GetDepth(ColumnCoord{ 7, -8 }) == Approx(1.0f).margin(0.001));
    const std::vector<WaterLayer> layers = GetLayers(water, ColumnCoord{ 0, 3 });
    REQUIRE(layers.size() == 2);
    CHECK(layers[0].Floor == 4.0f);
    CHECK(layers[0].Ceiling == std::numeric_limits<float>::infinity());
    CHECK(layers[0].Depth == 0.0f);
    CHECK(layers[1].Floor == 0.0f);
    CHECK(layers[1].Ceiling == 3.0f);
    CHECK(layers[1].Depth == Approx(1.0f).margin(0.001));
}

TEST_CASE("A bridge that the water does not reach changes nothing in a river", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.BottomFriction = GENERATE(0.0, RiverFriction);
    CAPTURE(desc.BottomFriction);
    Water river = MakeArea(desc, [](const ColumnCoord&) { return Column{}; });
    Water withBridge = MakeArea(desc, Bridge);
    for (Water* water : { &river, &withBridge })
    {
        fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(*water, column, 0.0, column.X < 0 ? 2.0f : 1.0f); });
    }
    for (int32_t i = 0; i < 200; ++i)
    {
        river.Step();
        withBridge.Step();
        fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
            CAPTURE(i, column);
            const WaterLayer expected = GetLayers(river, column).back();
            const WaterLayer lowest = GetLayers(withBridge, column).back();
            // Not the same bits: next to the bridge, the water moves in two parts, through the pipes in the grids and the others
            REQUIRE(lowest.Depth == Approx(expected.Depth).margin(0.00001));
            REQUIRE(lowest.Velocity.X == Approx(expected.Velocity.X).margin(0.00001));
            REQUIRE(lowest.Velocity.Y == Approx(expected.Velocity.Y).margin(0.00001));
        });
    }
}

TEST_CASE("Water above a bridge flows over it too, and stands at one level", "[water][layers]")
{
    constexpr float Level = 5.0f;
    Water water = MakeArea(ValidDesc, Bridge);
    // The open columns, and the bridge with the water under pressure below it and 1 m on its deck
    Add(water, ColumnCoord{ -6, 0 }, 0.0, 16.0f * (14.0f * Level + 2.0f * (Level + 1.0f)));
    RunSteps(water, 4000);

    CHECK(water.GetDepth(ColumnCoord{ -8, 0 }) == Approx(Level).margin(0.005));
    CHECK(water.GetDepth(ColumnCoord{ 7, 0 }) == Approx(Level).margin(0.005));
    for (const WaterLayer& layer : GetLayers(water, ColumnCoord{ 1, 0 }))
    {
        CHECK(GetLevel(layer) == Approx(Level).margin(0.005));
    }
}

TEST_CASE("Water rises to the same level on the other side of a tunnel that goes down and up again", "[water][layers]")
{
    Water water = MakeArea(ValidDesc, Siphon);
    Add(water, ColumnCoord{ -6, 0 }, 0.0, 600.0f);
    RunSteps(water, 6000);

    const float level = water.GetDepth(ColumnCoord{ -8, 0 });
    CHECK(level > 1.0f);
    CHECK(water.GetDepth(ColumnCoord{ 7, 0 }) == Approx(level).margin(0.005));
    const std::vector<WaterLayer> layers = GetLayers(water, ColumnCoord{ 0, 0 });
    REQUIRE(layers.size() == 2);
    CHECK(layers[0].Depth == 0.0f); // On the wall
    CHECK(GetLevel(layers[1]) == Approx(level).margin(0.005));
    CHECK(GetTotalDepth(water) == Approx(600.0).epsilon(VolumeTolerance));
}

TEST_CASE("Layers that are not open to each other are not joined", "[water][layers]")
{
    // A tunnel under flat ground that ends inside it, and one that ends at the height where the other starts
    const Scene scene = [](const ColumnCoord& column) {
        if (column.Y != 0 || column.X < -2 || column.X > 2)
        {
            return Column{};
        }
        return column.X < 0 ? Column{ 0.0f, { Gap{ -3.0f, -2.0f } } } : Column{ 0.0f, { Gap{ -2.0f, -1.0f } } };
    };
    Water water = MakeArea(ValidDesc, scene);
    Add(water, ColumnCoord{ 1, 0 }, -1.5, 9.0f);
    Add(water, ColumnCoord{ -5, 0 }, 0.0, 10.0f);
    RunSteps(water, 2000);

    CHECK(GetLayers(water, ColumnCoord{ -1, 0 })[1].Depth == 0.0f);
    // Under pressure, and still held in the tunnel of three columns
    CHECK(GetLayers(water, ColumnCoord{ 2, 0 })[1].Depth == Approx(3.0f).margin(0.001));
}

TEST_CASE("A tunnel does not change the water over it that it is not joined to", "[water][layers]")
{
    const auto run = [](const Scene& scene) {
        Water water = MakeArea(ValidDesc, scene);
        Add(water, ColumnCoord{ -5, 1 }, 5.0, 100.0f);
        RunSteps(water, 200);
        std::vector<float> depths;
        fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { depths.push_back(water.GetDepth(column)); });
        return depths;
    };
    const auto getGround = [](const ColumnCoord& column) { return static_cast<float>(-column.X) * 0.25f; };
    // Exactly the same
    CHECK(run([&](const ColumnCoord& column) { return Column{ getGround(column), { Gap{ -9.0f, -7.0f } } }; })
        == run([&](const ColumnCoord& column) { return Column{ getGround(column), {} }; }));
}

TEST_CASE("The amount of water in all layers does not change and no depth is below 0", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.BottomFriction = GENERATE(0.0, RiverFriction);
    CAPTURE(desc.BottomFriction);
    Water water = MakeArea(desc, RandomLayers);
    Add(water, ColumnCoord{ -7, -7 }, 10.0, 200.0f);
    Add(water, ColumnCoord{ 3, 2 }, -100.0, 50.0f);
    for (int32_t i = 0; i < 1000; ++i)
    {
        water.Step();
        const std::vector<float> depths = GetDepths(water);
        REQUIRE(std::ranges::all_of(depths, [](float depth) { return std::isfinite(depth) && depth >= 0.0f; }));
    }
    CHECK(GetTotalDepth(water) == Approx(250.0).epsilon(VolumeTolerance));
}

TEST_CASE("The water in the layers does not depend on how the area is divided into chunks", "[water][layers]")
{
    const double friction = GENERATE(0.0, RiverFriction);
    CAPTURE(friction);
    const auto run = [friction](int32_t chunkShift, bool reverseChunks) {
        WaterDesc desc = ValidDesc;
        desc.Space.ChunkShift = chunkShift;
        desc.BottomFriction = friction;
        Water water = MakeArea(desc, RandomLayers, reverseChunks);
        Add(water, ColumnCoord{ -1, -1 }, 10.0, 100.0f);
        Add(water, ColumnCoord{ 4, 7 }, -100.0, 30.0f);
        RunSteps(water, 300);
        return GetDepths(water);
    };
    // Exactly the same, also for the order the chunks were created in
    const std::vector<float> expected = run(3, false);
    CHECK(run(3, true) == expected);
    CHECK(run(0, false) == expected);
    CHECK(run(1, true) == expected);
    CHECK(run(2, false) == expected);
}

TEST_CASE("Water that runs through dry layers and drains away does not depend on the chunks", "[water][layers]")
{
    // The chunks whose layers are dry are left out of the step, and become wet and dry again as the water passes.
    // Which layers those are depends on the size of the chunks, but it must change nothing.
    const double friction = GENERATE(0.0, RiverFriction);
    const bool isTowardPositive = GENERATE(true, false);
    CAPTURE(friction, isTowardPositive);
    // Two floors under a roof, which go down in steps to a ditch without a roof at the end
    const Scene scene = [isTowardPositive](const ColumnCoord& column) {
        const int32_t distance = isTowardPositive ? column.X - AreaFirst : AreaLast - column.X;
        const float floor = static_cast<float>(AreaLast - AreaFirst - distance) * 0.5f;
        return distance == AreaLast - AreaFirst ? Column{ -2.0f, {} }
                                                : Column{ 20.0f, { Gap{ floor + 3.0f, floor + 5.0f }, Gap{ floor, floor + 2.0f } } };
    };
    const auto run = [&](int32_t chunkShift) {
        WaterDesc desc = ValidDesc;
        desc.Space.ChunkShift = chunkShift;
        desc.BottomFriction = friction;
        Water water = MakeArea(desc, scene);
        // Over the roof, so it only drains the top layers
        REQUIRE(water.Enqueue(SetWaterDrainCommand{ 0, WorldPos{ -8.0, -8.0, 20.0 }, WorldPos{ 8.0, 8.0, 20.0 } }).IsSuccess());
        // Enough for all the water to run out where nothing slows it. With friction, a thin film stays
        constexpr int32_t StepsPerPour = 60;
        std::vector<float> values;
        for (int32_t pour = 0; pour < 2; ++pour)
        {
            Add(water, ColumnCoord{ isTowardPositive ? AreaFirst : AreaLast, 2 }, -100.0, 5.0f);
            for (int32_t i = 0; i < StepsPerPour; ++i)
            {
                water.Step();
                fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
                    water.ForEachLayer(column,
                        [&values](const WaterLayer& layer) { values.insert(values.end(), { layer.Depth, layer.Velocity.X, layer.Velocity.Y }); });
                });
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

TEST_CASE("Water that comes back to a dry tunnel exit has no velocity left from the water that ran out of it", "[water][layers]")
{
    // A tunnel at X = -1 that ends over lower ground without a roof
    const Scene scene = [](const ColumnCoord& column) {
        if (column.X >= 0)
        {
            return Column{ -2.0f, {} };
        }
        return column.X == -1 ? Column{ 20.0f, { Gap{ 0.0f, 3.0f } } } : Column{ 20.0f, {} };
    };
    const auto run = [&scene](bool hasTunnelWater) {
        Water water = MakeArea(ValidDesc, scene);
        REQUIRE(water.Enqueue(SetWaterDrainCommand{ 0, WorldPos{ 0.0, -8.0, 0.0 }, WorldPos{ 8.0, 8.0, 0.0 } }).IsSuccess());
        if (hasTunnelWater)
        {
            for (int32_t y = AreaFirst; y <= AreaLast; ++y)
            {
                Add(water, ColumnCoord{ -1, y }, 0.0, 2.0f);
            }
        }
        RunSteps(water, 1000);
        REQUIRE(GetTotalDepth(water) == 0.0);

        // Next to the exit, so the water reaches it during the step, over the ground
        REQUIRE(water.Enqueue(RemoveWaterDrainCommand{ 0 }).IsSuccess());
        for (int32_t y = AreaFirst; y <= AreaLast; ++y)
        {
            Add(water, ColumnCoord{ 1, y }, 0.0, 10.0f);
        }
        water.Step();
        return GetLayers(water, ColumnCoord{ 0, 0 })[0];
    };
    const WaterLayer expected = run(false);
    REQUIRE(expected.Velocity.X < 0.0f);
    const WaterLayer exit = run(true);
    CHECK(exit.Depth == expected.Depth);
    CHECK(exit.Velocity.X == expected.Velocity.X);
    CHECK(exit.Velocity.Y == expected.Velocity.Y);
}

TEST_CASE("Water in a tunnel that was dug open and drained has no velocity left from the water that ran in it", "[water][layers]")
{
    // Small chunks, so the top layer over the tunnel is left out of the step until it is dug open
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = 0;
    const Scene tunnel = [](const ColumnCoord& column) { return column.Y == 1 ? Column{ 20.0f, { Gap{ 0.0f, 3.0f } } } : Column{ 20.0f, {} }; };
    const Scene ditch = [](const ColumnCoord& column) { return Column{ column.Y == 1 ? 0.0f : 20.0f, {} }; };
    const auto run = [&](bool hasTunnelWater) {
        Water water = MakeArea(desc, tunnel);
        if (hasTunnelWater)
        {
            Add(water, ColumnCoord{ AreaFirst, 1 }, 0.0, 20.0f);
        }
        RunSteps(water, 30); // Still flowing
        ChangeGround(water, ditch);
        REQUIRE(water.Enqueue(SetWaterDrainCommand{ 0, WorldPos{ -8.0, -8.0, 0.0 }, WorldPos{ 8.0, 8.0, 0.0 } }).IsSuccess());
        water.Step();
        REQUIRE(GetTotalDepth(water) == 0.0);

        REQUIRE(water.Enqueue(RemoveWaterDrainCommand{ 0 }).IsSuccess());
        Add(water, ColumnCoord{ 0, 1 }, 0.0, 10.0f);
        water.Step();
        return GetLayers(water, ColumnCoord{ 0, 1 })[0];
    };
    const WaterLayer expected = run(false);
    const WaterLayer layer = run(true);
    CHECK(layer.Depth == expected.Depth);
    CHECK(layer.Velocity.X == expected.Velocity.X);
    CHECK(layer.Velocity.Y == expected.Velocity.Y);
}

TEST_CASE("Water in many joined layers stays calm up to the longest step that is allowed", "[water][layers]")
{
    // Every other column is open, and the ones between have floors at every 2 m, so each open layer has 4 pipes on each side.
    // All of them are under water, so all the pipes carry waves
    constexpr float Level = 9.0f;
    const Scene scene = [](const ColumnCoord& column) {
        return (column.X + column.Y) % 2 == 0 ? Column{} : Column{ 6.0f, { Gap{ 4.0f, 5.0f }, Gap{ 2.0f, 3.0f }, Gap{ 0.0f, 1.0f } } };
    };
    WaterDesc desc = ValidDesc;
    desc.FlowDamping = GENERATE(0.0, 2.0);
    desc.BottomFriction = GENERATE(0.0, RiverFriction);
    CAPTURE(desc.FlowDamping, desc.BottomFriction);
    // The longest step that passes, found by halving the range
    double valid = 0.001;
    double invalid = 1.0;
    for (int32_t i = 0; i < 40; ++i)
    {
        desc.StepSeconds = (valid + invalid) / 2.0;
        (Validate(desc, EarthGravity).IsSuccess() ? valid : invalid) = desc.StepSeconds;
    }
    desc.StepSeconds = valid;

    Water water = MakeArea(desc, scene);
    constexpr float WaveHeight = 0.01f;
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        const float level = (column.X + column.Y) % 2 == 0 ? Level + WaveHeight : Level - WaveHeight;
        for (const WaterLayer& layer : GetLayers(water, column))
        {
            Add(water, column, layer.Floor, level - layer.Floor);
        }
    });
    // As in the test of the top layer alone. Over the limit, the range grows until the water splits into dry and deep columns
    constexpr float MaxRange = 80.0f * WaveHeight;
    for (int32_t i = 0; i < 2000; ++i)
    {
        water.Step();
        float lowest = Level;
        float highest = Level;
        fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
            water.ForEachLayer(column, [&](const WaterLayer& layer) {
                lowest = std::min(lowest, GetLevel(layer));
                highest = std::max(highest, GetLevel(layer));
            });
        });
        REQUIRE(highest - lowest < MaxRange);
    }
}

TEST_CASE("Friction in pipes that share a side is that of their own width and opening", "[water][layers]")
{
    // An open column next to a bridge with water over and under it, so the two pipes between them share the width
    constexpr float OpenDepth = 4.0f;
    constexpr float DeckHeight = 2.0f;
    constexpr float CeilingHeight = 1.0f;
    constexpr float BridgeLevel = 3.0f;
    // The water is as deep over the deck as in the open column, and fills the opening under the bridge
    constexpr float DepthOver = OpenDepth - DeckHeight;
    constexpr float DepthUnder = CeilingHeight;
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = 0;
    desc.BottomFriction = 100.0; // So strong that one step shows it
    Water water = MakeWater(desc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, [](const ColumnCoord&) { return Column{}; });
    CreateChunk(water, ColumnChunkCoord{ 1, 0 }, [](const ColumnCoord&) { return Column{ DeckHeight, { Gap{ 0.0f, CeilingHeight } } }; });
    Add(water, ColumnCoord{ 0, 0 }, 0.0, OpenDepth);
    Add(water, ColumnCoord{ 1, 0 }, DeckHeight, BridgeLevel - DeckHeight);
    Add(water, ColumnCoord{ 1, 0 }, 0.0, BridgeLevel);
    water.Step();

    const fudo::water::FlowSettings settings = fudo::water::MakeFlowSettings(desc, EarthGravity);
    const auto getAddedDepth = [&](float passedDepth) {
        const float weight = passedDepth / (DepthOver + DepthUnder);
        const float flowBefore = (OpenDepth - BridgeLevel) * weight * settings.FlowPerLevel;
        return fudo::water::GetFlowAfterFriction(flowBefore, passedDepth, settings.Friction / weight) * settings.DepthPerFlow;
    };
    const float addedOver = getAddedDepth(DepthOver);
    const float addedUnder = getAddedDepth(DepthUnder);
    const std::vector<WaterLayer> layers = GetLayers(water, ColumnCoord{ 1, 0 });
    CHECK(layers[0].Depth - (BridgeLevel - DeckHeight) == Approx(addedOver).epsilon(0.001));
    CHECK(layers[1].Depth - BridgeLevel == Approx(addedUnder).epsilon(0.001));
    CHECK(OpenDepth - water.GetDepth(ColumnCoord{ 0, 0 }) == Approx(addedOver + addedUnder).epsilon(0.001));
}

TEST_CASE("Added water goes to the lowest layer whose ceiling is above it", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = 0; // One column, so nothing can flow away
    Water water = MakeWater(desc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, [](const ColumnCoord&) { return Column{ 10.0f, { Gap{ 5.0f, 8.0f }, Gap{ 0.0f, 2.0f } } }; });

    const auto getChangedLayer = [&](double height) {
        const std::vector<WaterLayer> before = GetLayers(water, ColumnCoord{ 0, 0 });
        Add(water, ColumnCoord{ 0, 0 }, height, 1.0f);
        water.Step();
        const std::vector<WaterLayer> after = GetLayers(water, ColumnCoord{ 0, 0 });
        for (std::size_t i = 0; i < after.size(); ++i)
        {
            if (after[i].Depth == before[i].Depth + 1.0f)
            {
                return i;
            }
        }
        return after.size();
    };
    CHECK(getChangedLayer(100.0) == 0);
    CHECK(getChangedLayer(10.0) == 0);
    CHECK(getChangedLayer(9.0) == 0); // In the solid part under the top layer
    CHECK(getChangedLayer(8.0) == 0);
    CHECK(getChangedLayer(7.9) == 1);
    CHECK(getChangedLayer(3.0) == 1);
    CHECK(getChangedLayer(1.0) == 2);
    CHECK(getChangedLayer(-50.0) == 2);
    CHECK(GetTotalDepth(water) == 8.0);
}

TEST_CASE("A position belongs to the lowest layer whose ceiling is above it", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = 0;
    Water water = MakeWater(desc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, [](const ColumnCoord&) { return Column{ 10.0f, { Gap{ 5.0f, 8.0f }, Gap{ 0.0f, 2.0f } } }; });
    Add(water, ColumnCoord{ 0, 0 }, 10.0, 0.5f);
    Add(water, ColumnCoord{ 0, 0 }, 5.0, 1.0f);
    Add(water, ColumnCoord{ 0, 0 }, 0.0, 3.0f); // Under pressure
    water.Step();

    const auto check = [&water](double height, float floor, float depth, bool isUnderwater) {
        CAPTURE(height);
        const WorldPos pos{ 0.5, 0.5, height };
        const std::optional<WaterLayer> layer = water.FindLayer(pos);
        REQUIRE(layer.has_value());
        CHECK(layer->Floor == floor);
        CHECK(layer->Depth == depth);
        CHECK(water.IsUnderwater(pos) == isUnderwater);
    };
    check(100.0, 10.0f, 0.5f, false);
    check(10.4, 10.0f, 0.5f, true);
    check(9.0, 10.0f, 0.5f, false); // In the solid part under the top layer
    check(8.0, 10.0f, 0.5f, false);
    check(7.9, 5.0f, 1.0f, false);
    check(5.9, 5.0f, 1.0f, true);
    check(3.0, 5.0f, 1.0f, false);
    check(2.0, 5.0f, 1.0f, false); // At the ceiling, below the level of the water under pressure
    check(1.9, 0.0f, 3.0f, true);
    check(-50.0, 0.0f, 3.0f, false);
    const double nan = std::numeric_limits<double>::quiet_NaN();
    check(nan, 10.0f, 0.5f, false);

    CHECK_FALSE(water.FindLayer(WorldPos{ 1.5, 0.5, 1.0 }).has_value());
    CHECK_FALSE(water.FindLayer(WorldPos{ nan, 0.5, 1.0 }).has_value());
    CHECK_FALSE(water.IsUnderwater(WorldPos{ 1.5, 0.5, 1.0 }));
}

TEST_CASE("A source adds to the layer that the middle of its box belongs to", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = 0;
    Water water = MakeWater(desc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, [](const ColumnCoord&) { return Column{ 10.0f, { Gap{ 5.0f, 8.0f }, Gap{ 0.0f, 2.0f } } }; });

    const float stepDepth = static_cast<float>(ValidDesc.StepSeconds);
    const auto check = [&](double bottom, double top, const std::vector<float>& expected) {
        CAPTURE(bottom, top);
        const std::vector<WaterLayer> before = GetLayers(water, ColumnCoord{ 0, 0 });
        REQUIRE(water.Enqueue(SetWaterSourceCommand{ 0, WorldPos{ 0.0, 0.0, bottom }, WorldPos{ 1.0, 1.0, top }, 1.0f }).IsSuccess());
        water.Step();
        const std::vector<WaterLayer> after = GetLayers(water, ColumnCoord{ 0, 0 });
        REQUIRE(after.size() == expected.size());
        for (std::size_t i = 0; i < after.size(); ++i)
        {
            CHECK(after[i].Depth - before[i].Depth == Approx(expected[i]).margin(1e-6));
        }
    };
    check(10.0, 12.0, { stepDepth, 0.0f, 0.0f });
    check(1.0, 11.0, { 0.0f, stepDepth, 0.0f });
    check(-3.0, 3.0, { 0.0f, 0.0f, stepDepth });
}

TEST_CASE("A drain empties every layer from the bottom to the top of its box", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = 0;
    const auto check = [&desc](double bottom, double top, const std::vector<float>& expected) {
        CAPTURE(bottom, top);
        Water water = MakeWater(desc);
        CreateChunk(water, ColumnChunkCoord{ 0, 0 }, [](const ColumnCoord&) { return Column{ 10.0f, { Gap{ 5.0f, 8.0f }, Gap{ 0.0f, 2.0f } } }; });
        for (const double height : { 10.0, 5.0, 0.0 })
        {
            Add(water, ColumnCoord{ 0, 0 }, height, 1.0f);
        }
        REQUIRE(water.Enqueue(SetWaterDrainCommand{ 0, WorldPos{ 0.0, 0.0, bottom }, WorldPos{ 1.0, 1.0, top } }).IsSuccess());
        water.Step();
        CHECK(GetDepths(water) == expected);
    };
    check(10.0, 12.0, { 0.0f, 1.0f, 1.0f });
    check(8.0, 12.0, { 0.0f, 1.0f, 1.0f }); // From the ceiling of the second layer
    check(5.0, 7.0, { 1.0f, 0.0f, 1.0f });
    check(6.0, 6.0, { 1.0f, 0.0f, 1.0f });
    check(-3.0, 1.0, { 1.0f, 1.0f, 0.0f });
    check(1.0, 6.0, { 1.0f, 0.0f, 0.0f });
    check(6.0, 11.0, { 0.0f, 0.0f, 1.0f });
    check(-3.0, 11.0, { 0.0f, 0.0f, 0.0f });
}

TEST_CASE("Sources and drains follow the ground when it changes", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = 0;
    const Scene hill = [](const ColumnCoord&) { return Column{ 10.0f, {} }; };
    const Scene cave = [](const ColumnCoord&) { return Column{ 10.0f, { Gap{ 0.0f, 3.0f } } }; };
    Water water = MakeWater(desc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, hill);
    const WorldPos min{ 0.0, 0.0, 0.0 };
    const WorldPos max{ 1.0, 1.0, 2.0 };

    // In the hill, so its water comes out on top until a cave is dug
    REQUIRE(water.Enqueue(SetWaterSourceCommand{ 0, min, max, 30.0f }).IsSuccess());
    water.Step();
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 })[0].Depth == Approx(1.0f));
    ChangeGround(water, cave);
    water.Step();
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 })[0].Depth == Approx(1.0f));
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 })[1].Depth == Approx(1.0f));

    REQUIRE(water.Enqueue(SetWaterDrainCommand{ 0, min, max }).IsSuccess());
    water.Step();
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 })[0].Depth == Approx(1.0f));
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 })[1].Depth == 0.0f);
    ChangeGround(water, hill);
    water.Step();
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 })[0].Depth == 0.0f);
}

TEST_CASE("The surface under a floor does not mix with the water on it", "[water][layers]")
{
    Water water = MakeArea(ValidDesc, [](const ColumnCoord&) { return Column{ 4.0f, { Gap{ 0.0f, 3.0f } } }; });
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        Add(water, column, 0.0, 1.0f);
        Add(water, column, 4.0, 2.0f);
    });
    water.Step();

    const auto check = [&water](double height, float level, float depth) {
        CAPTURE(height);
        const std::optional<WaterSurface> surface = water.FindSurface(WorldPos{ 0.9, 0.2, height });
        REQUIRE(surface.has_value());
        CHECK(surface->Level == Approx(level));
        CHECK(surface->Depth == Approx(depth));
    };
    check(0.5, 1.0f, 1.0f);
    check(2.9, 1.0f, 1.0f);
    check(3.0, 6.0f, 2.0f);
    check(5.0, 6.0f, 2.0f);
}

TEST_CASE("The surface goes on smoothly from a river to under a bridge", "[water][layers]")
{
    Water water = MakeArea(ValidDesc, Bridge);
    SECTION("Calm")
    {
        fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, 1.0f); });
        water.Step();
        for (double x = -3.0; x <= 5.0; x += 0.125)
        {
            CAPTURE(x);
            const std::optional<WaterSurface> surface = water.FindSurface(WorldPos{ x, 0.5, 0.5 });
            REQUIRE(surface.has_value());
            CHECK(surface->Level == Approx(1.0f));
            CHECK(surface->Depth == Approx(1.0f));
        }
        // On the deck, which is dry
        const std::optional<WaterSurface> deck = water.FindSurface(WorldPos{ 1.0, 0.5, 4.5 });
        REQUIRE(deck.has_value());
        CHECK(deck->Level == Approx(4.0f));
        CHECK(deck->Depth == 0.0f);
    }
    SECTION("Flowing")
    {
        fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, column.X < 0 ? 2.0f : 1.0f); });
        RunSteps(water, 15);
        constexpr double Distance = 1.0 / 256.0;
        // The levels of two columns differ by less than 1 m, so this far apart, they can differ only by this part of it
        constexpr float MaxChange = static_cast<float>(Distance) * 1.01f;
        float before = water.FindSurface(WorldPos{ -3.0, 0.5, 0.5 })->Level;
        for (double x = -3.0 + Distance; x <= 5.0; x += Distance)
        {
            const float level = water.FindSurface(WorldPos{ x, 0.5, 0.5 })->Level;
            if (std::abs(level - before) > MaxChange)
            {
                CAPTURE(x, before);
                CHECK(level == Approx(before));
            }
            before = level;
        }
        // The water flows under the bridge
        CHECK(water.FindSurface(WorldPos{ 1.0, 0.5, 0.5 })->Velocity.X > 0.1f);
    }
}

TEST_CASE("The walls of a tunnel count as dry columns, whatever water is over them", "[water][layers]")
{
    Water water =
        MakeArea(ValidDesc, [](const ColumnCoord& column) { return column.Y == 0 ? Column{ 10.0f, { Gap{ 0.0f, 3.0f } } } : Column{ 10.0f, {} }; });
    for (int32_t x = AreaFirst; x <= AreaLast; ++x)
    {
        Add(water, ColumnCoord{ x, 0 }, 0.0, 1.0f);
        for (int32_t y = AreaFirst; y <= AreaLast; ++y)
        {
            Add(water, ColumnCoord{ x, y }, 10.0, 2.0f); // A lake on the hill
        }
    }
    water.Step();
    for (const double y : { 0.0, 0.25, 0.5, 0.75 })
    {
        CAPTURE(y);
        const std::optional<WaterSurface> surface = water.FindSurface(WorldPos{ 0.5, y, 0.5 });
        REQUIRE(surface.has_value());
        CHECK(surface->Level == Approx(1.0f));
        CHECK(surface->Depth == Approx(1.0 - std::abs(y - 0.5)));
    }
}

TEST_CASE("The surface does not jump at the entrance of a tunnel into a hill", "[water][layers]")
{
    // A river along X that enters a tunnel at X 1. The banks and the hill are higher than the ceiling
    Water water = MakeArea(ValidDesc, [](const ColumnCoord& column) {
        if (column.Y != 0)
        {
            return Column{ 10.0f, {} };
        }
        return column.X < 1 ? Column{} : Column{ 10.0f, { Gap{ 0.0f, 3.0f } } };
    });
    for (int32_t x = AreaFirst; x <= AreaLast; ++x)
    {
        Add(water, ColumnCoord{ x, 0 }, 0.0, x < 1 ? 2.0f : 1.0f);
    }
    RunSteps(water, 5);

    constexpr double Distance = 1e-6;
    for (const double y : { 0.01, 0.25, 0.5, 0.75, 0.99 })
    {
        CAPTURE(y);
        const std::optional<WaterSurface> outside = water.FindSurface(WorldPos{ 1.0 - Distance, y, 0.5 });
        const std::optional<WaterSurface> inside = water.FindSurface(WorldPos{ 1.0 + Distance, y, 0.5 });
        REQUIRE(outside.has_value());
        REQUIRE(inside.has_value());
        CHECK(inside->Level == Approx(outside->Level).margin(1e-4));
        CHECK(inside->Depth == Approx(outside->Depth).margin(1e-4));
        CHECK(inside->Velocity.X > 0.1f);
        CHECK(inside->Velocity.X == Approx(outside->Velocity.X).margin(1e-4));
    }
}

TEST_CASE("The surface near the ceiling of a tunnel goes on where the ceiling gets lower", "[water][layers]")
{
    // Down by half a meter at X 0
    Water water = MakeArea(ValidDesc,
        [](const ColumnCoord& column) { return column.X < 0 ? Column{ 10.0f, { Gap{ 0.0f, 3.0f } } } : Column{ 10.0f, { Gap{ -0.5f, 2.5f } } }; });
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, column.X < 0 ? 1.0f : 1.5f); });
    water.Step();
    // Above the ceiling of the next column, but in the space of its own
    const std::optional<WaterSurface> surface = water.FindSurface(WorldPos{ -0.125, 0.5, 2.9 });
    REQUIRE(surface.has_value());
    CHECK(surface->Level == Approx(1.0f));
    CHECK(surface->Depth == Approx(1.0f + 0.375f * 0.5f));
}

TEST_CASE("A tunnel does not change the surface over it, and the height changes nothing without one", "[water][layers]")
{
    const auto getGroundHeight = [](const ColumnCoord& column) { return static_cast<float>((column.X * 5 + column.Y * 3) & 3); };
    const auto makeWater = [&](const std::vector<Gap>& gaps) {
        Water water = MakeArea(ValidDesc, [&](const ColumnCoord& column) { return Column{ getGroundHeight(column), gaps }; });
        Add(water, ColumnCoord{ 0, 0 }, 10.0, 40.0f);
        RunSteps(water, 20);
        return water;
    };
    const Water plain = makeWater({});
    const Water tunnel = makeWater({ Gap{ -5.0f, -2.0f } });
    for (double y = -7.9; y < 7.9; y += 0.7)
    {
        for (double x = -7.9; x < 7.9; x += 0.7)
        {
            CAPTURE(x, y);
            const WaterSurface expected = *plain.FindSurface(WorldPos{ x, y, 0.0 });
            const auto check = [&expected](const std::optional<WaterSurface>& surface) {
                REQUIRE(surface.has_value());
                CHECK(surface->Level == expected.Level);
                CHECK(surface->Depth == expected.Depth);
                CHECK(surface->Velocity.X == expected.Velocity.X);
                CHECK(surface->Velocity.Y == expected.Velocity.Y);
            };
            check(plain.FindSurface(WorldPos{ x, y, -100.0 }));
            check(plain.FindSurface(WorldPos{ x, y, 100.0 }));
            check(tunnel.FindSurface(WorldPos{ x, y, 0.0 }));
            check(tunnel.FindSurface(WorldPos{ x, y, 100.0 }));
        }
    }
}

TEST_CASE("The velocity points through the bridge, also in the open water next to it", "[water][layers]")
{
    Water water = MakeArea(ValidDesc, Bridge);
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, column.X < 0 ? 2.0f : 1.0f); });
    RunSteps(water, 30); // 1 s, so the wave has passed the bridge

    for (int32_t x = -1; x <= 2; ++x)
    {
        CAPTURE(x);
        const WaterLayer lowest = GetLayers(water, ColumnCoord{ x, 0 }).back();
        CHECK(lowest.Velocity.X > 0.1f);
        CHECK(lowest.Velocity.Y == Approx(0.0f).margin(1e-4));
    }
    // The other ways to read the top layer count the water that flows under the bridge too
    const ColumnCoord entrance{ -1, 0 };
    const float expected = GetLayers(water, entrance)[0].Velocity.X;
    CHECK(water.FindSurface(WorldPos{ -0.5, 0.5, 0.0 })->Velocity.X == Approx(expected));
    std::vector<WaterVelocity> velocities(static_cast<std::size_t>(GetCellsPerChunk(ValidDesc.Space)));
    const ColumnChunkCoord chunk = CellToChunk(ValidDesc.Space, entrance);
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        if (water.GetDepthView(i).GetCoord() == chunk)
        {
            water.GetVelocities(i, velocities);
        }
    }
    CHECK(velocities[static_cast<std::size_t>(LocalToIndex(ValidDesc.Space, CellToLocal(ValidDesc.Space, entrance)))].X == expected);
}

TEST_CASE("The lower layers of the chunks are the ones that each column gives", "[water][layers]")
{
    Water water = MakeArea(ValidDesc, RandomLayers);
    Add(water, ColumnCoord{ -7, -7 }, 10.0, 200.0f);
    Add(water, ColumnCoord{ 3, 2 }, -100.0, 50.0f);
    RunSteps(water, 50); // Still flowing

    int32_t wetCount = 0;
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        const ColumnChunkCoord chunk = water.GetDepthView(i).GetCoord();
        std::vector<std::pair<ColumnCoord, WaterLayer>> expected;
        for (int32_t index = 0; index < GetCellsPerChunk(ValidDesc.Space); ++index)
        {
            const ColumnCoord column = ChunkToCell(ValidDesc.Space, chunk) + IndexToLocal(ValidDesc.Space, index);
            for (const WaterLayer& layer : GetLayers(water, column) | std::views::drop(1)) // Without the top layer
            {
                expected.emplace_back(column, layer);
            }
        }

        std::size_t count = 0;
        water.ForEachLowerLayer(i, [&](const ColumnCoord& column, const WaterLayer& layer) {
            REQUIRE(count < expected.size());
            CHECK(column == expected[count].first);
            CHECK(layer.Floor == expected[count].second.Floor);
            CHECK(layer.Ceiling == expected[count].second.Ceiling);
            CHECK(layer.Depth == expected[count].second.Depth);
            CHECK(layer.Velocity == expected[count].second.Velocity);
            wetCount += layer.Depth > 0.0f ? 1 : 0;
            ++count;
        });
        CHECK(count == expected.size());
    }
    CHECK(wetCount > 0);
}

TEST_CASE("The filled height of a layer ends at its ceiling", "[water][layers]")
{
    CHECK(GetFilledHeight(WaterLayer{ 1.0f, 3.0f, 0.5f, {} }) == 0.5f);
    CHECK(GetFilledHeight(WaterLayer{ 1.0f, 3.0f, 5.0f, {} }) == 2.0f);
    CHECK(GetFilledHeight(WaterLayer{ 1.0f, std::numeric_limits<float>::infinity(), 5.0f, {} }) == 5.0f);
}

TEST_CASE("Water flows through a tunnel into a chunk that is added later", "[water][layers]")
{
    // The tunnel goes on through both chunks, under walls that stop the water on the ground
    const Scene scene = [](const ColumnCoord& column) { return Column{ column.X == 0 ? 0.0f : 20.0f, { Gap{ -3.0f, -2.0f } } }; };
    const Scene shaft = [&scene](const ColumnCoord& column) { return column.X == 0 ? Column{ -3.0f, {} } : scene(column); };
    Water water = MakeWater(ValidDesc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, shaft);
    Add(water, ColumnCoord{ 0, 0 }, 0.0, 16.0f);
    RunSteps(water, 1000);
    CHECK(GetLayers(water, ColumnCoord{ 3, 0 }).back().Depth == Approx(1.0f).margin(0.001));

    CreateChunk(water, ColumnChunkCoord{ 1, 0 }, scene);
    RunSteps(water, 3000);
    CHECK(GetLayers(water, ColumnCoord{ 7, 0 }).back().Depth == Approx(0.5f).margin(0.001));
}

TEST_CASE("Giving the water the same ground and layers again changes nothing at all", "[water][layers]")
{
    const Scene scene = GENERATE(Scene(Bridge), Scene(Siphon));
    const auto run = [&scene](bool changesGround) {
        Water water = MakeArea(ValidDesc, scene);
        Add(water, ColumnCoord{ -6, 0 }, 0.0, 400.0f);
        RunSteps(water, 50);
        if (changesGround)
        {
            ChangeGround(water, scene);
        }
        RunSteps(water, 50);
        return GetDepths(water);
    };
    CHECK(run(true) == run(false));
}

TEST_CASE("Ground that is dug down to a tunnel lets the water in", "[water][layers]")
{
    const Scene scene = [](const ColumnCoord& column) { return column.X == 0 ? Column{} : Column{ 0.0f, { Gap{ -3.0f, -2.0f } } }; };
    const Scene dug = [&scene](const ColumnCoord& column) { return column == ColumnCoord{ 0, 0 } ? Column{ -3.0f, {} } : scene(column); };
    Water water = MakeWater(ValidDesc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, scene);
    fudo::core::ForEachColumnInBox(
        ColumnBox{ ColumnCoord{ 0, 0 }, ColumnCoord{ 3, 3 } }, [&](const ColumnCoord& column) { Add(water, column, 0.0, 0.25f); });
    RunSteps(water, 100);
    CHECK(GetLayers(water, ColumnCoord{ 1, 0 })[1].Depth == 0.0f);
    ChangeGround(water, dug);
    RunSteps(water, 2000);
    CHECK(GetLayers(water, ColumnCoord{ 3, 3 })[1].Depth > 0.1f);
}

TEST_CASE("A river keeps its water and its flow when a bridge is placed and removed", "[water][layers]")
{
    const Scene river = [](const ColumnCoord&) { return Column{}; };
    Water water = MakeArea(ValidDesc, river);
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, column.X < 0 ? 2.0f : 1.0f); });
    RunSteps(water, 10);
    const ColumnCoord column{ 0, 0 };
    const WaterLayer before = GetLayers(water, column).front();
    const std::vector<float> depthsBefore = GetDepths(water);
    REQUIRE(before.Velocity.X > 0.1f);

    // The bridge is above the water
    ChangeGround(water, Bridge);
    const std::vector<WaterLayer> under = GetLayers(water, column);
    REQUIRE(under.size() == 2);
    CHECK(under[0].Depth == 0.0f);
    CHECK(under[1].Depth == before.Depth);
    CHECK(under[1].Velocity.X == before.Velocity.X);
    // The river next to the bridge goes on too
    CHECK(GetLayers(water, ColumnCoord{ -1, 0 }).front().Velocity.X > 0.1f);

    ChangeGround(water, river);
    CHECK(GetDepths(water) == depthsBefore);
    CHECK(GetLayers(water, column).front().Velocity.X == before.Velocity.X);
}

TEST_CASE("A bridge placed in deep water divides it, and removing it adds the water up", "[water][layers]")
{
    const Scene sea = [](const ColumnCoord&) { return Column{}; };
    // The water is 5 m deep, and the bridge is from 2 m to 3 m
    const Scene sunkBridge = [](const ColumnCoord& column) { return column.X == 0 ? Column{ 3.0f, { Gap{ 0.0f, 2.0f } } } : Column{}; };
    Water water = MakeArea(ValidDesc, sea);
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, 5.0f); });
    RunSteps(water, 1);
    const double total = GetTotalDepth(water);

    ChangeGround(water, sunkBridge);
    const std::vector<WaterLayer> divided = GetLayers(water, ColumnCoord{ 0, 0 });
    CHECK(divided[0].Depth == 3.0f);
    CHECK(divided[1].Depth == 2.0f);
    CHECK(GetTotalDepth(water) == Approx(total).epsilon(VolumeTolerance));

    // Under the bridge, the depth grows until it stands for the pressure of the water around it
    RunSteps(water, 3000);
    const std::vector<WaterLayer> calm = GetLayers(water, ColumnCoord{ 0, 0 });
    CHECK(GetLevel(calm[0]) == Approx(GetLevel(calm[1])).margin(0.01));

    ChangeGround(water, sea);
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 }).front().Depth == Approx(calm[0].Depth + calm[1].Depth));
    CHECK(GetTotalDepth(water) == Approx(total).epsilon(VolumeTolerance));

    // It spreads, and the water stands as it did before the bridge
    RunSteps(water, 3000);
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 }).front().Depth == Approx(5.0f).margin(0.01));
}

TEST_CASE("A layer that is divided keeps the water of the layers over it apart", "[water][layers]")
{
    // One tunnel becomes two, under ground with its own water
    const Scene tunnel = [](const ColumnCoord&) { return Column{ 10.0f, { Gap{ 0.0f, 5.0f } } }; };
    const Scene twoTunnels = [](const ColumnCoord&) { return Column{ 10.0f, { Gap{ 3.0f, 5.0f }, Gap{ 0.0f, 2.0f } } }; };
    Water water = MakeWater(ValidDesc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, tunnel);
    fudo::core::ForEachColumnInBox(ColumnBox{ ColumnCoord{ 0, 0 }, ColumnCoord{ 3, 3 } }, [&](const ColumnCoord& column) {
        Add(water, column, 10.0, 1.0f);
        Add(water, column, 0.0, 3.0f);
    });
    RunSteps(water, 1);

    ChangeGround(water, twoTunnels);
    const std::vector<WaterLayer> layers = GetLayers(water, ColumnCoord{ 1, 1 });
    REQUIRE(layers.size() == 3);
    CHECK(layers[0].Depth == 1.0f);
    CHECK(layers[1].Depth == 1.0f);
    CHECK(layers[2].Depth == 2.0f);

    ChangeGround(water, tunnel);
    CHECK(GetLayers(water, ColumnCoord{ 1, 1 })[1].Depth == 3.0f);
    CHECK(GetLayers(water, ColumnCoord{ 1, 1 })[0].Depth == 1.0f);
}

TEST_CASE("Filling in a tunnel at once pushes its water out at the ends, not onto the hill", "[water][layers]")
{
    // A hill along Y from X -5 to 4, with a tunnel through it in the row Y = 0. With small chunks, the tunnel passes several.
    const auto isHill = [](const ColumnCoord& column) { return column.X >= -5 && column.X <= 4; };
    const Scene hill = [&](const ColumnCoord& column) { return Column{ isHill(column) ? 10.0f : 0.0f, {} }; };
    const Scene tunnel = [&](const ColumnCoord& column) {
        return isHill(column) && column.Y == 0 ? Column{ 10.0f, { Gap{ 0.0f, 2.0f } } } : hill(column);
    };
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(1, 2, 3);
    const bool reverseChunks = GENERATE(false, true);
    CAPTURE(desc.Space.ChunkShift, reverseChunks);
    Water water = MakeArea(desc, tunnel, reverseChunks);
    for (int32_t x = -5; x <= 4; ++x)
    {
        Add(water, ColumnCoord{ x, 0 }, 0.0, 1.0f);
    }
    RunSteps(water, 1);
    const double total = GetTotalDepth(water);

    ChangeGround(water, hill);
    CHECK(GetTotalDepth(water) == Approx(total).epsilon(VolumeTolerance));
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        const std::vector<WaterLayer> layers = GetLayers(water, column);
        REQUIRE(layers.size() == 1);
        if (isHill(column))
        {
            CHECK(layers.front().Depth == 0.0f);
        }
    });
    // How much goes to which end depends on the order of the chunks
    CHECK(GetLayers(water, ColumnCoord{ -6, 0 }).front().Depth > 0.0f);
    CHECK(GetLayers(water, ColumnCoord{ 5, 0 }).front().Depth > 0.0f);
}

TEST_CASE("The layers joined to a filled tunnel in one chunk get the same amounts of its water", "[water][layers]")
{
    // Two shafts at the ends of a tunnel of two columns
    const Scene filled = [](const ColumnCoord& column) { return Column{ column.Y == 0 && (column.X == 0 || column.X == 3) ? 0.0f : 10.0f, {} }; };
    const Scene tunnel = [&](const ColumnCoord& column) {
        return column.Y == 0 && (column.X == 1 || column.X == 2) ? Column{ 10.0f, { Gap{ 0.0f, 2.0f } } } : filled(column);
    };
    Water water = MakeWater(ValidDesc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, tunnel);
    for (int32_t x = 0; x < 4; ++x)
    {
        Add(water, ColumnCoord{ x, 0 }, 0.0, 1.0f);
    }
    RunSteps(water, 1);

    ChangeGround(water, filled);
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 }).front().Depth == 2.0f);
    CHECK(GetLayers(water, ColumnCoord{ 3, 0 }).front().Depth == 2.0f);
    CHECK(GetLayers(water, ColumnCoord{ 1, 0 }).front().Depth == 0.0f);
}

TEST_CASE("Water with no way out of a filled layer goes to the layer above", "[water][layers]")
{
    const Scene cave = [](const ColumnCoord& column) {
        return column == ColumnCoord{ 1, 1 } ? Column{ 10.0f, { Gap{ 5.0f, 6.0f }, Gap{ 0.0f, 2.0f } } } : Column{ 10.0f, {} };
    };
    const Scene upperOnly = [](const ColumnCoord& column) {
        return column == ColumnCoord{ 1, 1 } ? Column{ 10.0f, { Gap{ 5.0f, 6.0f } } } : Column{ 10.0f, {} };
    };
    const Scene filled = [](const ColumnCoord&) { return Column{ 10.0f, {} }; };
    Water water = MakeWater(ValidDesc);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, cave);
    Add(water, ColumnCoord{ 1, 1 }, 0.0, 0.5f);
    RunSteps(water, 1);

    SECTION("One at a time")
    {
        ChangeGround(water, upperOnly);
        CHECK(GetLayers(water, ColumnCoord{ 1, 1 })[1].Depth == 0.5f);
        ChangeGround(water, filled);
    }
    SECTION("Both at once")
    {
        ChangeGround(water, filled);
    }
    CHECK(GetLayers(water, ColumnCoord{ 1, 1 }).front().Depth == 0.5f);
}

TEST_CASE("The amount of water does not change while the layers change at random", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(1, 2, 3);
    CAPTURE(desc.Space.ChunkShift);
    std::mt19937 random(7);
    // mt19937 gives the same numbers everywhere, unlike the distributions of the standard library
    const Scene randomScene = [&random](const ColumnCoord&) {
        Column column;
        float height = 12.0f;
        column.GroundHeight = height;
        for (uint32_t count = random() % 4; count > 0; --count)
        {
            const float ceiling = height - 1.0f - static_cast<float>(random() % 2);
            const float floor = ceiling - 1.0f - static_cast<float>(random() % 2);
            column.LowerGaps.push_back(Gap{ floor, ceiling });
            height = floor;
        }
        // Sometimes open to the sky down to the first gap
        if (!column.LowerGaps.empty() && random() % 3 == 0)
        {
            column.GroundHeight = column.LowerGaps.front().Floor;
            column.LowerGaps.erase(column.LowerGaps.begin());
        }
        return column;
    };
    Water water = MakeArea(desc, randomScene);
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, 1.5f); });
    RunSteps(water, 5);
    const double total = GetTotalDepth(water);
    for (int32_t i = 0; i < 40; ++i)
    {
        ChangeGround(water, randomScene);
        CHECK(GetTotalDepth(water) == Approx(total).epsilon(VolumeTolerance));
        RunSteps(water, 5);
        const std::vector<float> depths = GetDepths(water);
        CHECK(std::ranges::all_of(depths, [](float depth) { return depth >= 0.0f; }));
        CHECK(GetTotalDepth(water) == Approx(total).epsilon(VolumeTolerance));
    }
}

TEST_CASE("Wrong ground and layers are rejected and change nothing", "[water][layers]")
{
    Water water = MakeArea(ValidDesc, Bridge);
    Add(water, ColumnCoord{ 0, 0 }, 0.0, 1.0f);
    RunSteps(water, 5);
    const std::vector<float> depths = GetDepths(water);

    // The ground cannot go through a lower layer
    ChunkGround ground = GetGround(ValidDesc.Space, ColumnChunkCoord{ 0, 0 }, Bridge);
    ground.GroundHeights[0] = 1.0f;
    CHECK(water.SetGroundHeights(ColumnChunkCoord{ 0, 0 }, ground.GroundHeights, ground.LowerLayers).GetError().Code == ErrorCode::InvalidArgument);
    CHECK(*water.TryGetGroundHeight(ColumnCoord{ 0, 0 }) == 4.0f);
    CHECK(GetDepths(water) == depths);
}

TEST_CASE("Wrong lower layers are rejected and create nothing", "[water][layers]")
{
    constexpr float NaN = std::numeric_limits<float>::quiet_NaN();
    const std::vector<float> ground(static_cast<std::size_t>(GetCellsPerChunk(ValidDesc.Space)), 0.0f);
    const std::vector<LowerWaterLayer> layers = GENERATE(std::vector{ LowerWaterLayer{ -1, -2.0f, -1.0f } },
        std::vector{ LowerWaterLayer{ 16, -2.0f, -1.0f } },                                    // Outside the chunk
        std::vector{ LowerWaterLayer{ 1, -2.0f, -1.0f }, LowerWaterLayer{ 0, -2.0f, -1.0f } }, // Not in the order of the columns
        std::vector{ LowerWaterLayer{ 0, -4.0f, -3.0f }, LowerWaterLayer{ 0, -2.0f, -1.0f } }, // From the lowest to the highest
        std::vector{ LowerWaterLayer{ 0, -3.0f, -1.0f }, LowerWaterLayer{ 0, -4.0f, -2.0f } }, // Overlapping
        std::vector{ LowerWaterLayer{ 0, -1.0f, 1.0f } },                                      // Through the ground height
        std::vector{ LowerWaterLayer{ 0, -1.0f, -1.0f } },                                     // Without a height
        std::vector{ LowerWaterLayer{ 0, NaN, -1.0f } },
        std::vector{ LowerWaterLayer{ 0, -2.0f, NaN } },
        std::vector{ LowerWaterLayer{ 0, -2.0f * MaxWaterGroundHeight, -1.0f } });
    Water water = MakeWater(ValidDesc);
    CHECK(water.CreateChunk(ColumnChunkCoord{ 0, 0 }, ground, layers).GetError().Code == ErrorCode::InvalidArgument);
    CHECK(water.GetChunkCount() == 0);
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 }).empty());
}

TEST_CASE("Layers at the ends of the range of chunk coordinates have no neighbor past them", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = 0;
    Water water = MakeWater(desc);
    const int32_t end = GENERATE(std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max());
    CreateChunk(water, ColumnChunkCoord{ end, end }, [](const ColumnCoord&) { return Column{ 0.0f, { Gap{ -2.0f, -1.0f } } }; });
    Add(water, ColumnCoord{ end, end }, -2.0, 1.0f);
    RunSteps(water, 10);
    CHECK(GetLayers(water, ColumnCoord{ end, end })[1].Depth == 1.0f);
}

namespace
{
/**
 * @struct LowerSurface
 * @brief A copy of a surface from Water::ForEachLowerSurface.
 */
struct LowerSurface
{
    [[nodiscard]] const LowerWaterSurfaceColumn& Get(const ColumnCoord& column) const
    {
        const ColumnCoord offset = column - First;
        return Columns[static_cast<std::size_t>(offset.Y * Size + offset.X)];
    }

    /** The first column with the border. */
    ColumnCoord First;
    int32_t Size;
    std::vector<LowerWaterSurfaceColumn> Columns;
};

/** The surfaces of the chunk that a column is in. */
std::vector<LowerSurface> GetLowerSurfaces(const Water& water, const ColumnCoord& column)
{
    const ColumnSpace& space = water.GetSpace();
    const ColumnChunkCoord chunk = CellToChunk(space, column);
    std::vector<LowerSurface> surfaces;
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        if (water.GetDepthView(i).GetCoord() != chunk)
        {
            continue;
        }
        const ColumnCoord first = ChunkToCell(space, chunk) - ColumnCoord{ LowerWaterSurfaceBorder, LowerWaterSurfaceBorder };
        water.ForEachLowerSurface(i, [&](std::span<const LowerWaterSurfaceColumn> columns) {
            const int32_t size = GetLowerWaterSurfaceSize(space);
            REQUIRE(columns.size() == static_cast<std::size_t>(size * size));
            surfaces.push_back(LowerSurface{ first, size, { columns.begin(), columns.end() } });
        });
    }
    return surfaces;
}

/** Whether another surface draws the water at a height in a column of a surface. */
bool IsDrawnByOther(const LowerWaterSurfaceColumn& column, float height)
{
    return column.OtherHeights.Floor <= height && height <= column.OtherHeights.Ceiling;
}

/** Whether a place at a height in a column gets its water from the surface. */
bool IsOwnHeight(const LowerWaterSurfaceColumn& column, float height)
{
    return column.OwnHeights.Floor <= height && height <= column.OwnHeights.Ceiling;
}

/** The same bridge, over a river with a closed cave deep under it. */
Column BridgeOverCave(const ColumnCoord& column)
{
    Column result = Bridge(column);
    result.LowerGaps.push_back(Gap{ -10.0f, -8.0f });
    return result;
}

/** The same bridge and cave, with a shaft between them under the bridge. */
Column BridgeOverShaft(const ColumnCoord& column)
{
    const bool isBridge = column.X == 0 || column.X == 1;
    return isBridge ? Column{ 4.0f, { Gap{ -10.0f, 3.0f } } } : BridgeOverCave(column);
}

/** Whether the lower surfaces draw the water at a height in a column, so the surface of the top layer must not. */
bool IsTopDrawnByOther(const Water& water, const ColumnCoord& column, float height)
{
    const ColumnSpace& space = water.GetSpace();
    std::vector<HeightRange> heights(static_cast<std::size_t>(GetCellsPerChunk(space)));
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        if (water.GetDepthView(i).GetCoord() == CellToChunk(space, column))
        {
            const bool hasHeights = water.GetLowerSurfaceHeights(i, heights);
            const HeightRange& found = heights[static_cast<std::size_t>(LocalToIndex(space, CellToLocal(space, column)))];
            const bool isDrawn = found.Floor <= height && height <= found.Ceiling;
            CHECK((hasHeights || !isDrawn));
            return isDrawn;
        }
    }
    return false;
}

/** A tunnel along X through a hill of 5 m, 1 column wide. */
Column Tunnel(const ColumnCoord& column)
{
    if (column.X < -2 || column.X > 5)
    {
        return Column{};
    }
    return column.Y == 1 ? Column{ 5.0f, { Gap{ 0.0f, 2.0f } } } : Column{ 5.0f, {} };
}

/** Adds 2 m of water to the columns on one side of the hill. Not all at one place, since it would splash onto the hill. */
void FillInFrontOfTunnel(Water& water)
{
    fudo::core::ForEachColumnInBox(ColumnBox{ ColumnCoord{ AreaFirst, AreaFirst }, ColumnCoord{ -3, AreaLast } },
        [&](const ColumnCoord& column) { Add(water, column, 0.0, 2.0f); });
}

/** Adds a little rain to every column that is higher than the water in front of the tunnel, and advances one step, so it is still there. */
void RainOnHill(Water& water)
{
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        if (const float ground = GetLayers(water, column).front().Floor; ground > 2.0f)
        {
            Add(water, column, ground, 0.05f);
        }
    });
    water.Step();
}

/** Two tunnels along X through a hill, one right over the other. */
Column TwoTunnels(const ColumnCoord& column)
{
    if (column.X < -2 || column.X > 5)
    {
        return Column{};
    }
    return column.Y == 1 ? Column{ 10.0f, { Gap{ 6.0f, 8.0f }, Gap{ 0.0f, 2.0f } } } : Column{ 10.0f, {} };
}
} // namespace

TEST_CASE("The surface under a bridge goes on in the open water next to it", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, Bridge);
    Add(water, ColumnCoord{ -6, 0 }, 0.0, 256.0f);
    RunSteps(water, 3000);

    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, ColumnCoord{ 0, 0 });
    REQUIRE(surfaces.size() == 1);
    // Under the bridge, in the open water before and after it, and under the bridge in the next chunk
    for (const ColumnCoord& column : { ColumnCoord{ 0, 1 }, ColumnCoord{ -2, 1 }, ColumnCoord{ 3, 1 }, ColumnCoord{ 1, 5 } })
    {
        CAPTURE(column);
        CHECK(surfaces[0].Get(column).Level == Approx(1.0f).margin(0.001));
        CHECK(surfaces[0].Get(column).Depth == Approx(1.0f).margin(0.001));
    }
    // Each column is drawn by one surface: the first open ones in the chunk by this one too, and the next chunks by their own
    CHECK_FALSE(IsDrawnByOther(surfaces[0].Get(ColumnCoord{ 0, 1 }), 1.0f));
    CHECK_FALSE(IsDrawnByOther(surfaces[0].Get(ColumnCoord{ 1, 3 }), 1.0f));
    CHECK(IsDrawnByOther(surfaces[0].Get(ColumnCoord{ -1, 1 }), 1.0f));
    CHECK_FALSE(IsDrawnByOther(surfaces[0].Get(ColumnCoord{ 2, 1 }), 1.0f));
    CHECK(IsDrawnByOther(surfaces[0].Get(ColumnCoord{ 0, 4 }), 1.0f));
    // The chunk beside the bridge has no lower layers, but the last column of the open water in front of it (X 2 to 4)
    const std::vector<LowerSurface> besideBridge = GetLowerSurfaces(water, ColumnCoord{ 4, 0 });
    REQUIRE(besideBridge.size() == 1);
    CHECK_FALSE(IsDrawnByOther(besideBridge[0].Get(ColumnCoord{ 4, 1 }), 1.0f));
    CHECK(IsDrawnByOther(besideBridge[0].Get(ColumnCoord{ 5, 1 }), 1.0f));
    CHECK(GetLowerSurfaces(water, ColumnCoord{ -8, 0 }).empty());
}

TEST_CASE("There is no surface without water under the top layer", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, Bridge);
    CHECK(GetLowerSurfaces(water, ColumnCoord{ 0, 0 }).empty());

    // On the deck, held there
    const Scene pool = [](const ColumnCoord& column) {
        return column == ColumnCoord{ 1, 1 } ? Column{ 4.0f, { Gap{ 0.0f, 3.0f } } } : Column{ 9.0f, {} };
    };
    Water waterOnTop = MakeArea(ValidDesc, pool);
    Add(waterOnTop, ColumnCoord{ 1, 1 }, 5.0, 1.0f);
    RunSteps(waterOnTop, 2);
    CHECK(GetLowerSurfaces(waterOnTop, ColumnCoord{ 0, 0 }).empty());
}

TEST_CASE("The surface in a tunnel goes on flat into its walls", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, Tunnel);
    FillInFrontOfTunnel(water);
    RunSteps(water, 4000);

    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, ColumnCoord{ 0, 1 });
    REQUIRE(surfaces.size() == 1);
    const float level = surfaces[0].Get(ColumnCoord{ 1, 1 }).Level;
    CHECK(level > 0.5f);
    for (const int32_t y : { -1, 0, 2, 3 })
    {
        CAPTURE(y);
        const LowerWaterSurfaceColumn& wall = surfaces[0].Get(ColumnCoord{ 1, y });
        CHECK(wall.Level == Approx(level).margin(0.001));
        CHECK(wall.Depth == 0.0f);
        CHECK_FALSE(IsDrawnByOther(wall, wall.Level));
    }
}

TEST_CASE("A surface does not go into the space behind a thin wall", "[water][layers][surface]")
{
    // Two tunnels at the same height with one column between them, and water in one
    const Scene scene = [](const ColumnCoord& column) {
        return column.Y == 0 || column.Y == 2 ? Column{ 5.0f, { Gap{ 0.0f, 2.0f } } } : Column{ 5.0f, {} };
    };
    Water water = MakeArea(ValidDesc, scene);
    Add(water, ColumnCoord{ 0, 0 }, 1.0, 16.0f);
    RunSteps(water, 4000);

    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, ColumnCoord{ 0, 0 });
    REQUIRE(surfaces.size() == 1);
    CHECK(surfaces[0].Get(ColumnCoord{ 1, 0 }).Depth == Approx(1.0f).margin(0.01));
    CHECK(surfaces[0].Get(ColumnCoord{ 1, 2 }).Depth == 0.0f);
    CHECK_FALSE(IsDrawnByOther(surfaces[0].Get(ColumnCoord{ 1, 1 }), 1.0f));
    CHECK(IsDrawnByOther(surfaces[0].Get(ColumnCoord{ 1, 2 }), 1.0f));
}

TEST_CASE("The surface of water under pressure is at the ceiling", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, Siphon);
    Add(water, ColumnCoord{ -6, 0 }, 0.0, 600.0f);
    RunSteps(water, 6000);

    REQUIRE(GetLevel(GetLayers(water, ColumnCoord{ 0, 0 })[1]) > 1.0f);
    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, ColumnCoord{ 0, 0 });
    REQUIRE(surfaces.size() == 1);
    CHECK(surfaces[0].Get(ColumnCoord{ 0, 0 }).Level == -2.0f);
    CHECK(surfaces[0].Get(ColumnCoord{ 0, 0 }).Depth == 1.0f);
}

TEST_CASE("A passage that goes over itself has a surface for each turn", "[water][layers][surface]")
{
    // Down in a ring around (1, 1), 1 m in each column, so the ninth step is under the first
    const std::vector<ColumnCoord> ring{ { 0, 0 }, { 1, 0 }, { 2, 0 }, { 2, 1 }, { 2, 2 }, { 1, 2 }, { 0, 2 }, { 0, 1 } };
    const Scene scene = [&ring](const ColumnCoord& column) {
        Column result{ 50.0f, {} };
        const auto found = std::ranges::find(ring, column);
        if (found != ring.end())
        {
            const float step = static_cast<float>(found - ring.begin());
            for (const float turn : { 0.0f, 1.0f })
            {
                const float floor = 40.0f - step - turn * static_cast<float>(ring.size());
                result.LowerGaps.push_back(Gap{ floor, floor + 2.0f });
            }
        }
        return result;
    };
    Water water = MakeArea(ValidDesc, scene);
    Add(water, ring.front(), 41.0, 1.0f);
    Add(water, ring.front(), 33.0, 1.0f);

    water.Step();
    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, ColumnCoord{ 0, 0 });
    REQUIRE(surfaces.size() == 2);
    // Each has another turn in the same column
    CHECK(surfaces[0].Get(ring.front()).Level != Approx(surfaces[1].Get(ring.front()).Level).margin(1.0));
}

TEST_CASE("A shelf in the wall of a cave does not divide the surface of the lake under it", "[water][layers][surface]")
{
    constexpr float LakeDepth = 2.0f;
    constexpr ColumnCoord Shelf{ 0, 0 };
    const Scene scene = [&](const ColumnCoord& column) {
        return column == Shelf ? Column{ 30.0f, { Gap{ 23.0f, 24.0f }, Gap{ 0.0f, 20.0f } } } : Column{ 30.0f, { Gap{ 0.0f, 25.0f } } };
    };
    Water water = MakeArea(ValidDesc, scene);
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, LakeDepth); });
    water.Step();

    // Each column of the lake is drawn with the lake in all columns around it
    const ColumnBox chunk{ Shelf, ColumnCoord{ 3, 3 } };
    fudo::core::ForEachColumnInBox(chunk, [&](const ColumnCoord& column) {
        CAPTURE(column);
        int32_t drawnCount = 0;
        for (const LowerSurface& surface : GetLowerSurfaces(water, column))
        {
            const LowerWaterSurfaceColumn& drawn = surface.Get(column);
            if (drawn.Depth == 0.0f || IsDrawnByOther(drawn, drawn.Level))
            {
                continue;
            }
            ++drawnCount;
            const ColumnBox around{ column - ColumnCoord{ 1, 1 }, column + ColumnCoord{ 1, 1 } };
            fudo::core::ForEachColumnInBox(around, [&](const ColumnCoord& next) {
                CAPTURE(next);
                CHECK(surface.Get(next).Level == Approx(LakeDepth));
                CHECK(surface.Get(next).Depth == Approx(LakeDepth));
            });
        }
        CHECK(drawnCount == 1);
    });
}

TEST_CASE("The surface of a dry shelf is not drawn over the lake under it", "[water][layers][surface]")
{
    constexpr float LakeDepth = 2.0f;
    constexpr ColumnCoord Shelf{ 0, 0 };
    // Where the shelf is under the sky, it is the ground of the top layer
    const float shelfCeiling = GENERATE(24.0f, std::numeric_limits<float>::infinity());
    CAPTURE(shelfCeiling);
    const Scene scene = [&](const ColumnCoord& column) {
        if (column != Shelf)
        {
            return Column{ 30.0f, { Gap{ 0.0f, 25.0f } } };
        }
        const bool isOpen = shelfCeiling > 30.0f;
        return isOpen ? Column{ 23.0f, { Gap{ 0.0f, 20.0f } } } : Column{ 30.0f, { Gap{ 23.0f, shelfCeiling }, Gap{ 0.0f, 20.0f } } };
    };
    Water water = MakeArea(ValidDesc, scene);
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, LakeDepth); });
    water.Step();

    // In a dry column, a surface is drawn at the level of the water around it
    int32_t lakeCount = 0;
    for (const LowerSurface& surface : GetLowerSurfaces(water, Shelf))
    {
        const LowerWaterSurfaceColumn& shelf = surface.Get(Shelf);
        const bool isLake = shelf.Depth > 0.0f;
        lakeCount += isLake ? 1 : 0;
        CHECK(IsDrawnByOther(shelf, LakeDepth) == !isLake);
    }
    CHECK(lakeCount == 1);
}

TEST_CASE("The walls around a lake are drawn by exactly one surface", "[water][layers][surface]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(0, 1, 2, 3);
    CAPTURE(desc.Space.ChunkShift);
    constexpr float LakeDepth = 2.0f;
    // With walls across the chunks, and a dry shelf over a part of the lake and its walls
    constexpr float LakeRadius = 5.5f;
    const Scene scene = [&](const ColumnCoord& column) {
        const float distance = std::hypot(static_cast<float>(column.X), static_cast<float>(column.Y));
        Column result{ 30.0f, {} };
        if (column.X + column.Y > 5)
        {
            result.LowerGaps.push_back(Gap{ 10.0f, 12.0f });
        }
        if (distance < LakeRadius)
        {
            result.LowerGaps.push_back(Gap{ 0.0f, column.X + column.Y > 5 ? 9.0f : 11.0f });
        }
        return result;
    };
    Water water = MakeArea(desc, scene);
    const auto isLake = [&](const ColumnCoord& column) {
        return std::hypot(static_cast<float>(column.X), static_cast<float>(column.Y)) < LakeRadius;
    };
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        if (isLake(column))
        {
            Add(water, column, 0.0, LakeDepth);
        }
    });
    water.Step();

    // --- How many surfaces are drawn at the level of the lake ---
    const ColumnSpace& space = water.GetSpace();
    std::vector<std::pair<ColumnCoord, int32_t>> drawnCounts;
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { drawnCounts.emplace_back(column, 0); });
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        const ColumnCoord first = ChunkToCell(space, water.GetDepthView(i).GetCoord());
        // A mesh goes this far past its chunk
        const ColumnCoord wallColumns{ LowerWaterSurfaceWallColumns, LowerWaterSurfaceWallColumns };
        const int32_t lastLocal = GetChunkSizeInCells(space) - 1;
        const ColumnBox mesh{ first - wallColumns, first + ColumnCoord{ lastLocal, lastLocal } + wallColumns };
        for (const LowerSurface& surface : GetLowerSurfaces(water, first))
        {
            for (auto& [column, count] : drawnCounts)
            {
                const bool isInMesh = mesh.Min.X <= column.X && column.X <= mesh.Max.X && mesh.Min.Y <= column.Y && column.Y <= mesh.Max.Y;
                if (!isInMesh || IsDrawnByOther(surface.Get(column), LakeDepth))
                {
                    continue;
                }
                // A dry column is drawn only next to water
                bool isNextToWater = false;
                const ColumnBox around{ column - ColumnCoord{ 1, 1 }, column + ColumnCoord{ 1, 1 } };
                fudo::core::ForEachColumnInBox(
                    around, [&](const ColumnCoord& next) { isNextToWater = isNextToWater || surface.Get(next).Depth > 0.0f; });
                count += isNextToWater ? 1 : 0;
            }
        }
    }

    for (const auto& [column, count] : drawnCounts)
    {
        CAPTURE(column);
        bool isNextToLake = false;
        const ColumnBox around{ column - ColumnCoord{ 1, 1 }, column + ColumnCoord{ 1, 1 } };
        fudo::core::ForEachColumnInBox(around, [&](const ColumnCoord& next) { isNextToLake = isNextToLake || isLake(next); });
        CHECK(count == (isNextToLake ? 1 : 0));
    }
}

TEST_CASE("All water is drawn by exactly one surface", "[water][layers][surface]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(0, 1, 2, 3);
    CAPTURE(desc.Space.ChunkShift);
    const Scene scene = GENERATE(Scene(RandomLayers), Scene(Bridge), Scene(Tunnel), Scene(Siphon), Scene(BridgeOverCave), Scene(BridgeOverShaft));
    Water water = MakeArea(desc, scene);
    Add(water, ColumnCoord{ -7, -7 }, 10.0, 200.0f);
    Add(water, ColumnCoord{ 3, 2 }, -100.0, 50.0f);
    RunSteps(water, 100);

    int32_t lowerCount = 0;
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        CAPTURE(column);
        std::vector<float> expected;
        const std::vector<WaterLayer> layers = GetLayers(water, column);
        for (std::size_t i = 0; i < layers.size(); ++i)
        {
            if (layers[i].Depth > 0.0f)
            {
                expected.push_back(layers[i].Floor + GetFilledHeight(layers[i]));
                lowerCount += i > 0 ? 1 : 0;
            }
        }
        std::vector<float> drawn;
        if (layers[0].Depth > 0.0f && !IsTopDrawnByOther(water, column, GetLevel(layers[0])))
        {
            drawn.push_back(GetLevel(layers[0]));
        }
        for (const LowerSurface& surface : GetLowerSurfaces(water, column))
        {
            const LowerWaterSurfaceColumn& value = surface.Get(column);
            if (value.Depth > 0.0f && !IsDrawnByOther(value, value.Level))
            {
                drawn.push_back(value.Level);
            }
        }
        std::ranges::sort(expected);
        std::ranges::sort(drawn);
        CHECK(drawn == expected);
    });
    CHECK(lowerCount > 0);
}

TEST_CASE("Every place with water under the top layer gets its water from exactly one surface", "[water][layers][surface]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(0, 2, 3);
    CAPTURE(desc.Space.ChunkShift);
    const Scene scene = GENERATE(Scene(RandomLayers), Scene(Bridge), Scene(Tunnel), Scene(Siphon), Scene(BridgeOverCave), Scene(BridgeOverShaft));
    Water water = MakeArea(desc, scene);
    Add(water, ColumnCoord{ -7, -7 }, 10.0, 200.0f);
    Add(water, ColumnCoord{ 3, 2 }, -100.0, 50.0f);
    RunSteps(water, 100);

    int32_t lowerCount = 0;
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        CAPTURE(column);
        const std::vector<WaterLayer> layers = GetLayers(water, column);
        const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, column);
        for (std::size_t i = 1; i < layers.size(); ++i)
        {
            if (layers[i].Depth <= 0.0f)
            {
                continue;
            }
            ++lowerCount;
            // Also a little into the ground: things on the water of a full passage are at its ceiling
            const float level = layers[i].Floor + GetFilledHeight(layers[i]);
            for (const float height : { layers[i].Floor - 0.01f, layers[i].Floor, level, layers[i].Ceiling, layers[i].Ceiling + 0.01f })
            {
                CAPTURE(height);
                // Unless the level of another surface in its wall is nearer
                const bool isInLayer = height >= layers[i].Floor && height <= layers[i].Ceiling;
                const bool isNearWallLevel = std::ranges::any_of(surfaces, [&](const LowerSurface& surface) {
                    const LowerWaterSurfaceColumn& value = surface.Get(column);
                    return value.Depth == 0.0f && IsOwnHeight(value, value.Level) && std::abs(value.Level - height) <= 0.01f;
                });
                if (!isInLayer && isNearWallLevel)
                {
                    continue;
                }
                std::vector<float> found;
                for (const LowerSurface& surface : surfaces)
                {
                    if (IsOwnHeight(surface.Get(column), height))
                    {
                        found.push_back(surface.Get(column).Level);
                    }
                }
                CHECK(found == std::vector{ level });
            }
        }
        // The top layer is given only by a surface that draws it there
        if (layers[0].Depth > 0.0f)
        {
            const float level = GetLevel(layers[0]);
            for (const LowerSurface& surface : surfaces)
            {
                if (IsOwnHeight(surface.Get(column), level))
                {
                    CHECK(IsTopDrawnByOther(water, column, level));
                    CHECK(surface.Get(column).Level == level);
                }
            }
        }
    });
    CHECK(lowerCount > 0);
}

TEST_CASE("The places in the walls of a tunnel get the water of the tunnel, but not those near the ground over it", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, Tunnel);
    FillInFrontOfTunnel(water);
    RunSteps(water, 4000);

    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, ColumnCoord{ 0, 1 });
    REQUIRE(surfaces.size() == 1);
    // The tunnel is at Y 1. Y -1 is in the next chunk
    for (const int32_t y : { -1, 0, 2, 3 })
    {
        CAPTURE(y);
        const LowerWaterSurfaceColumn& wall = surfaces[0].Get(ColumnCoord{ 1, y });
        CHECK(IsOwnHeight(wall, wall.Level));
        CHECK_FALSE(IsOwnHeight(wall, 4.9f)); // The hill is 5 m high
    }
    CHECK_FALSE(IsOwnHeight(surfaces[0].Get(ColumnCoord{ 1, 4 }), 1.0f));
}

TEST_CASE("No place belongs to two surfaces, also in the walls between them", "[water][layers][surface]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(0, 2, 3);
    CAPTURE(desc.Space.ChunkShift);
    const Scene scene = GENERATE(Scene(RandomLayers), Scene(TwoTunnels), Scene(BridgeOverCave), Scene(BridgeOverShaft));
    Water water = MakeArea(desc, scene);
    Add(water, ColumnCoord{ -7, -7 }, 10.0, 200.0f);
    Add(water, ColumnCoord{ 3, 2 }, -100.0, 50.0f);
    RunSteps(water, 100);

    int32_t sharedCount = 0;
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        CAPTURE(column);
        const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, column);
        std::vector<float> heights;
        for (const LowerSurface& surface : surfaces)
        {
            const HeightRange& own = surface.Get(column).OwnHeights;
            if (own.Floor <= own.Ceiling)
            {
                // Around both ends, but not right at them, where two surfaces are divided
                heights.insert(heights.end(), { own.Floor - 0.01f, own.Floor + 0.01f, own.Ceiling - 0.01f, own.Ceiling + 0.01f });
                const float level = surface.Get(column).Level;
                if (level != own.Floor && level != own.Ceiling)
                {
                    heights.push_back(level);
                }
                ++sharedCount;
            }
        }
        for (const float height : heights)
        {
            CAPTURE(height);
            CHECK(std::ranges::count_if(surfaces, [&](const LowerSurface& surface) { return IsOwnHeight(surface.Get(column), height); }) <= 1);
        }
    });
    CHECK(sharedCount > 0);
}

TEST_CASE("The places in the walls of two tunnels over each other get the water of the nearer one", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, TwoTunnels);
    Add(water, ColumnCoord{ 1, 1 }, 0.5, 1.0f);
    Add(water, ColumnCoord{ 1, 1 }, 6.5, 1.0f);
    water.Step();

    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, ColumnCoord{ 0, 1 });
    REQUIRE(surfaces.size() == 2);
    const bool isFirstLower = surfaces[0].Get(ColumnCoord{ 1, 1 }).Level < surfaces[1].Get(ColumnCoord{ 1, 1 }).Level;
    const LowerWaterSurfaceColumn& lower = surfaces[isFirstLower ? 0 : 1].Get(ColumnCoord{ 1, 2 });
    const LowerWaterSurfaceColumn& upper = surfaces[isFirstLower ? 1 : 0].Get(ColumnCoord{ 1, 2 });
    CHECK(IsOwnHeight(lower, lower.Level));
    CHECK(IsOwnHeight(lower, 2.0f));
    CHECK_FALSE(IsOwnHeight(lower, 5.0f));
    CHECK(IsOwnHeight(upper, upper.Level));
    CHECK(IsOwnHeight(upper, 5.0f));
    CHECK_FALSE(IsOwnHeight(upper, 2.0f));
}

TEST_CASE("The surfaces have the same values as the top layer where they meet it", "[water][layers][surface]")
{
    // A cave under the river makes no difference
    Water water = MakeArea(ValidDesc, GENERATE(Scene(Bridge), Scene(BridgeOverCave)));
    Add(water, ColumnCoord{ -6, 0 }, 0.0, 256.0f);
    RunSteps(water, 60); // Still flowing

    // The bridge is at X 0 and 1. The surfaces meet between X -4 and -3, and between X 4 and 5
    for (const int32_t meeting : { -4, 4 })
    {
        CHECK(IsTopDrawnByOther(water, ColumnCoord{ meeting, 1 }, 1.0f) != IsTopDrawnByOther(water, ColumnCoord{ meeting + 1, 1 }, 1.0f));
        const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, ColumnCoord{ meeting == 4 ? 4 : -3, 1 });
        REQUIRE(surfaces.size() == 1);
        // Also the columns next to those, for the slope
        for (int32_t x = meeting - 1; x <= meeting + 2; ++x)
        {
            const ColumnCoord column{ x, 1 };
            CAPTURE(column);
            const WaterLayer top = GetLayers(water, column).front();
            CHECK(top.Depth > 0.0f);
            CHECK(surfaces[0].Get(column).Level == GetLevel(top));
            CHECK(surfaces[0].Get(column).Depth == top.Depth);
            CHECK(surfaces[0].Get(column).Velocity == top.Velocity);
        }
    }
}

TEST_CASE("The dry columns next to the water are drawn by exactly one surface", "[water][layers][surface]")
{
    // Rocks in the river at different distances from the bridge at X 0 and 1. The water goes on flat into them, so they are drawn too
    const int32_t rockX = GENERATE(-6, -5, -4, -3, -2, 3, 4, 5, 6);
    const auto isRock = [rockX](const ColumnCoord& column) { return column.X == rockX && (column.Y == 0 || column.Y == 1); };
    Water water = MakeArea(ValidDesc, [&](const ColumnCoord& column) { return isRock(column) ? Column{ 5.0f, {} } : Bridge(column); });
    Add(water, ColumnCoord{ -7, 0 }, 0.0, 256.0f);
    RunSteps(water, 3000);

    const int32_t chunkSize = GetChunkSizeInCells(water.GetSpace());
    for (const int32_t y : { 0, 1 })
    {
        const ColumnCoord rock{ rockX, y };
        CAPTURE(rock);
        int32_t drawnCount = IsTopDrawnByOther(water, rock, 1.0f) ? 0 : 1;
        // Also the surfaces of the chunks beside it, whose meshes go up to LowerWaterSurfaceWallColumns past them
        for (const int32_t chunkOffset : { -1, 0, 1 })
        {
            const ColumnCoord inChunk{ rockX + chunkOffset * chunkSize, y };
            const int32_t first = CellToChunk(water.GetSpace(), inChunk).X * chunkSize;
            if (rockX < first - LowerWaterSurfaceWallColumns || rockX >= first + chunkSize + LowerWaterSurfaceWallColumns)
            {
                continue;
            }
            for (const LowerSurface& surface : GetLowerSurfaces(water, inChunk))
            {
                const LowerWaterSurfaceColumn& value = surface.Get(rock);
                CHECK(value.Depth == 0.0f);
                drawnCount += IsDrawnByOther(value, 1.0f) ? 0 : 1;
            }
        }
        CHECK(drawnCount == 1);
    }
}

TEST_CASE("Water on the hill does not lift the surface at the entrance of a tunnel", "[water][layers][surface]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(0, 1, 2, 3);
    CAPTURE(desc.Space.ChunkShift);
    Water water = MakeArea(desc, Tunnel);
    FillInFrontOfTunnel(water);
    RunSteps(water, 4000);
    RainOnHill(water);

    // The tunnel is at Y 1, and its first column at X -2. Around it is the hill
    const ColumnCoord entrance{ -2, 1 };
    const float level = GetLevel(GetLayers(water, entrance)[1]);
    CHECK(level > 0.5f);
    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, entrance);
    REQUIRE(surfaces.size() == 1);
    for (int32_t x = -2; x <= 0; ++x)
    {
        for (const int32_t y : { -1, 0, 2, 3 })
        {
            const ColumnCoord hill{ x, y };
            CAPTURE(hill);
            const WaterLayer top = GetLayers(water, hill).front();
            CHECK(top.Depth > 0.0f);
            CHECK(surfaces[0].Get(hill).Level == Approx(level).margin(0.05));
            CHECK(surfaces[0].Get(hill).Depth == 0.0f);
            // The surface of the top layer has the water on the hill
            CHECK_FALSE(IsTopDrawnByOther(water, hill, GetLevel(top)));
            CHECK(IsDrawnByOther(surfaces[0].Get(hill), GetLevel(top)));
        }
    }
}

namespace
{
/**
 * A channel along X at Y 0 from X -4 to 0, between a high tunnel before it and a low one after it.
 * The hill of 5 m beside the channel is higher than the low tunnel.
 *
 * @param highCeiling The ceiling of the high tunnel.
 */
Column ChannelBetweenTunnels(const ColumnCoord& column, float highCeiling)
{
    if (column.X < -4)
    {
        return column.Y == 0 ? Column{ 10.0f, { Gap{ 0.0f, highCeiling } } } : Column{ 10.0f, {} };
    }
    if (column.Y != 0)
    {
        return Column{ 5.0f, {} };
    }
    return column.X <= 0 ? Column{} : Column{ 5.0f, { Gap{ 0.0f, 2.0f } } };
}

/** The same with a high tunnel that is higher than the hill, with water in the channel and on the hill. */
Water MakeChannelBetweenTunnels()
{
    Water water = MakeArea(ValidDesc, [](const ColumnCoord& column) { return ChannelBetweenTunnels(column, 8.0f); });
    for (int32_t x = -4; x <= 0; ++x)
    {
        Add(water, ColumnCoord{ x, 0 }, 0.0, 1.0f);
    }
    RainOnHill(water);
    return water;
}
} // namespace

TEST_CASE("Chunks next to each other have the same walls where only one of them has the higher tunnel near it", "[water][layers][surface]")
{
    const Water water = MakeChannelBetweenTunnels();
    // The second chunk starts at X 0, too far from the high tunnel to have it in its area
    const std::vector<LowerSurface> first = GetLowerSurfaces(water, ColumnCoord{ -1, 0 });
    const std::vector<LowerSurface> second = GetLowerSurfaces(water, ColumnCoord{ 0, 0 });
    REQUIRE(first.size() == 1);
    REQUIRE(second.size() == 1);
    for (int32_t x = -2; x <= 0; ++x)
    {
        for (int32_t y = -1; y <= 1; ++y)
        {
            const ColumnCoord column{ x, y };
            CAPTURE(column);
            CHECK(first[0].Get(column).Level == second[0].Get(column).Level);
            CHECK(first[0].Get(column).Depth == second[0].Get(column).Depth);
        }
    }
}

TEST_CASE("The surfaces change with a tunnel three chunks away that has an entrance near them", "[water][layers][surface]")
{
    Water water = MakeChannelBetweenTunnels();
    // In the border of the chunk from X 4
    const ColumnCoord hill{ 0, 1 };
    const ColumnCoord inChunk{ 4, 0 };
    Add(water, inChunk, 0.0, 1.0f);
    water.Step();
    const std::vector<LowerSurface> before = GetLowerSurfaces(water, inChunk);
    REQUIRE(before.size() == 1);

    const uint64_t lastSeen = water.GetRevision();
    const ColumnChunkCoord highTunnel{ -2, 0 };
    const ChunkGround lowered = GetGround(ValidDesc.Space, highTunnel, [](const ColumnCoord& column) { return ChannelBetweenTunnels(column, 2.0f); });
    REQUIRE(water.SetGroundHeights(highTunnel, lowered.GroundHeights, lowered.LowerLayers).IsSuccess());

    const std::vector<LowerSurface> after = GetLowerSurfaces(water, inChunk);
    REQUIRE(after.size() == 1);
    CHECK(after[0].Get(hill).Level != before[0].Get(hill).Level);
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        if (water.GetDepthView(i).GetCoord() == CellToChunk(ValidDesc.Space, inChunk))
        {
            CHECK(water.GetLowerSurfaceRevision(i) > lastSeen);
        }
    }
}

namespace
{
/** A channel in front of a low tunnel, and a higher tunnel up to X -10. The hill of 5 m is higher than the low tunnel only. */
Column ChannelAndFarTunnel(const ColumnCoord& column, float highCeiling)
{
    if (column.X < -9)
    {
        return column.Y == 1 ? Column{ 10.0f, { Gap{ 0.0f, highCeiling } } } : Column{ 10.0f, {} };
    }
    // The open ground in front of each of the tunnels
    if ((column.X == -9 && column.Y == 1) || (column.X > -9 && column.X <= 0 && column.Y == 0))
    {
        return Column{};
    }
    return column.X > 0 && column.Y == 0 ? Column{ 5.0f, { Gap{ 0.0f, 2.0f } } } : Column{ 5.0f, {} };
}
} // namespace

TEST_CASE("The surfaces change with a tunnel beyond a missing chunk", "[water][layers][surface]")
{
    Water water = MakeWater(ValidDesc);
    const ColumnChunkCoord highTunnel{ -3, 0 };
    // Not the one from X -8, next to the high tunnel
    for (const ColumnChunkCoord& chunk : { highTunnel, ColumnChunkCoord{ -1, 0 }, ColumnChunkCoord{ 0, 0 }, ColumnChunkCoord{ 1, 0 } })
    {
        CreateChunk(water, chunk, [](const ColumnCoord& column) { return ChannelAndFarTunnel(column, 8.0f); });
    }
    // In the border of the chunk from X 0
    const ColumnCoord hill{ -4, 1 };
    const ColumnCoord inChunk{ 0, 0 };
    for (int32_t x = -4; x <= 0; ++x)
    {
        Add(water, ColumnCoord{ x, 0 }, 0.0, 1.0f);
        Add(water, ColumnCoord{ x, 1 }, 5.0, 1.0f);
    }
    water.Step();
    const std::vector<LowerSurface> before = GetLowerSurfaces(water, inChunk);
    REQUIRE(before.size() == 1);

    const uint64_t lastSeen = water.GetRevision();
    const ChunkGround lowered = GetGround(ValidDesc.Space, highTunnel, [](const ColumnCoord& column) { return ChannelAndFarTunnel(column, 2.0f); });
    REQUIRE(water.SetGroundHeights(highTunnel, lowered.GroundHeights, lowered.LowerLayers).IsSuccess());

    const std::vector<LowerSurface> after = GetLowerSurfaces(water, inChunk);
    REQUIRE(after.size() == 1);
    CHECK(after[0].Get(hill).Level != before[0].Get(hill).Level);
    for (int32_t i = 0; i < water.GetChunkCount(); ++i)
    {
        if (water.GetDepthView(i).GetCoord() == CellToChunk(ValidDesc.Space, inChunk))
        {
            CHECK(water.GetLowerSurfaceRevision(i) > lastSeen);
        }
    }
}

TEST_CASE("Water on the hill makes no surface in a dry tunnel", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, Tunnel);
    RainOnHill(water);
    REQUIRE(GetLayers(water, ColumnCoord{ -2, 0 }).front().Depth > 0.0f);
    REQUIRE(GetLayers(water, ColumnCoord{ 1, 1 })[1].Depth == 0.0f);
    CHECK(GetLowerSurfaces(water, ColumnCoord{ 0, 1 }).empty());
}

TEST_CASE("The surface goes on over the hill where the entrance of a tunnel is deep under water", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, Tunnel);
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        const float ground = GetLayers(water, column).front().Floor;
        Add(water, column, ground, 8.0f - ground);
    });
    RunSteps(water, 2000);

    // In front of the tunnel, and on the hill on both sides of its entrance
    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, ColumnCoord{ -2, 1 });
    REQUIRE(surfaces.size() == 1);
    for (const ColumnCoord& column :
        { ColumnCoord{ -3, 1 }, ColumnCoord{ -3, 0 }, ColumnCoord{ -2, 0 }, ColumnCoord{ -2, 2 }, ColumnCoord{ -2, -1 } })
    {
        CAPTURE(column);
        const WaterLayer top = GetLayers(water, column).front();
        CHECK(GetLevel(top) > 7.0f);
        CHECK(surfaces[0].Get(column).Level == GetLevel(top));
        CHECK(surfaces[0].Get(column).Depth == top.Depth);
    }
}

TEST_CASE("The surface in a cave under an entrance goes on into its walls", "[water][layers][surface]")
{
    // A closed cave of one column, deep under the open water in front of the bridge
    const ColumnCoord cave{ -1, 1 };
    Water water = MakeArea(ValidDesc, [&](const ColumnCoord& column) {
        Column result = Bridge(column);
        if (column == cave)
        {
            result.LowerGaps.push_back(Gap{ -10.0f, -8.0f });
        }
        return result;
    });
    Add(water, cave, -9.0, 1.0f);
    RunSteps(water, 10);

    const float level = GetLevel(GetLayers(water, cave).back());
    CHECK(level > -10.0f);
    const std::vector<LowerSurface> surfaces = GetLowerSurfaces(water, cave);
    const auto surface = std::ranges::find_if(surfaces, [&](const LowerSurface& found) { return found.Get(cave).Level == level; });
    REQUIRE(surface != surfaces.end());
    for (const ColumnCoord& wall : { ColumnCoord{ -1, 0 }, ColumnCoord{ -1, 2 }, ColumnCoord{ -2, 1 }, ColumnCoord{ 0, 1 } })
    {
        CAPTURE(wall);
        CHECK(surface->Get(wall).Level == level);
        CHECK_FALSE(IsDrawnByOther(surface->Get(wall), level));
    }
}

TEST_CASE("Only the chunks with a new revision have changed", "[water][layers]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(0, 1, 2);
    // So large that water rests while it still moves a lot
    desc.RestFlow = GENERATE(0.0, 0.1);
    CAPTURE(desc.Space.ChunkShift, desc.RestFlow);
    const Scene scene = GENERATE(Scene(RandomLayers), Scene(Tunnel), Scene(Bridge));
    Water water = MakeArea(desc, scene);
    /** Everything that can be read from a chunk. */
    const auto readChunk = [&water](int32_t chunk) {
        std::vector<float> values;
        for (const float height : water.GetGroundHeightView(chunk).GetData())
        {
            values.push_back(height);
        }
        for (int32_t i = 0; i < GetCellsPerChunk(water.GetSpace()); ++i)
        {
            const ColumnCoord column = ChunkToCell(water.GetSpace(), water.GetDepthView(chunk).GetCoord()) + IndexToLocal(water.GetSpace(), i);
            water.ForEachLayer(column, [&values](const WaterLayer& layer) {
                values.insert(values.end(), { layer.Floor, layer.Ceiling, layer.Depth, layer.Velocity.X, layer.Velocity.Y });
            });
        }
        return values;
    };
    std::vector<std::vector<float>> lastValues;
    for (int32_t chunk = 0; chunk < water.GetChunkCount(); ++chunk)
    {
        lastValues.push_back(readChunk(chunk));
    }

    uint64_t lastSeen = water.GetRevision();
    int32_t unchangedCount = 0;
    const auto check = [&] {
        for (int32_t chunk = 0; chunk < water.GetChunkCount(); ++chunk)
        {
            std::vector<float> values = readChunk(chunk);
            if (water.GetChunkRevision(chunk) <= lastSeen)
            {
                CAPTURE(chunk);
                CHECK(std::ranges::equal(values, lastValues[static_cast<std::size_t>(chunk)]));
                ++unchangedCount;
            }
            lastValues[static_cast<std::size_t>(chunk)] = std::move(values);
        }
        lastSeen = water.GetRevision();
    };
    // Water comes, runs, is dug out and drained away, and comes again
    for (int32_t round = 0; round < 2; ++round)
    {
        CAPTURE(round);
        Add(water, ColumnCoord{ -7, 1 }, 0.0, 10.0f);
        for (int32_t i = 0; i < 40; ++i)
        {
            water.Step();
            check();
        }
        ChangeGround(water, round == 0 ? Scene(Tunnel) : Scene(Bridge));
        check();
        // One chunk only, so what it does to the others is seen
        const ColumnChunkCoord dug = CellToChunk(desc.Space, ColumnCoord{ 0, 1 });
        const ChunkGround ground = GetGround(desc.Space, dug, scene);
        REQUIRE(water.SetGroundHeights(dug, ground.GroundHeights, ground.LowerLayers).IsSuccess());
        check();
        REQUIRE(water.Enqueue(SetWaterDrainCommand{ 0, WorldPos{ -8.0, -8.0, -100.0 }, WorldPos{ 8.0, 8.0, 100.0 } }).IsSuccess());
        for (int32_t i = 0; i < 3; ++i)
        {
            water.Step();
            check();
        }
        REQUIRE(GetTotalDepth(water) == 0.0);
        REQUIRE(water.Enqueue(RemoveWaterDrainCommand{ 0 }).IsSuccess());
    }
    CHECK(unchangedCount > 0);
}

TEST_CASE("Only the surfaces with a new revision have changed", "[water][layers][surface]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(1, 2);
    // So large that water rests while it still moves a lot
    desc.RestFlow = GENERATE(0.0, 0.1);
    CAPTURE(desc.Space.ChunkShift, desc.RestFlow);
    const Scene scene = GENERATE(Scene(RandomLayers), Scene(Tunnel), Scene(Bridge));
    Water water = MakeWater(desc);
    /** Every value of the surfaces of a chunk. */
    const auto readSurfaces = [&water](int32_t chunk) {
        std::vector<float> values;
        water.ForEachLowerSurface(chunk, [&values](std::span<const LowerWaterSurfaceColumn> columns) {
            for (const LowerWaterSurfaceColumn& column : columns)
            {
                values.insert(values.end(), { column.Level, column.Depth, column.Velocity.X, column.Velocity.Y });
                values.insert(values.end(), { column.OtherHeights.Floor, column.OtherHeights.Ceiling });
                values.insert(values.end(), { column.OwnHeights.Floor, column.OwnHeights.Ceiling });
            }
        });
        return values;
    };
    std::vector<std::vector<float>> lastValues;
    uint64_t lastSeen = 0;
    int32_t unchangedCount = 0;
    int32_t unchangedWetCount = 0;
    const auto check = [&] {
        lastValues.resize(static_cast<std::size_t>(water.GetChunkCount()));
        for (int32_t chunk = 0; chunk < water.GetChunkCount(); ++chunk)
        {
            std::vector<float> values = readSurfaces(chunk);
            std::vector<float>& last = lastValues[static_cast<std::size_t>(chunk)];
            if (water.GetLowerSurfaceRevision(chunk) <= lastSeen)
            {
                CAPTURE(chunk);
                CHECK(values == last);
                ++unchangedCount;
                unchangedWetCount += values.empty() ? 0 : 1;
            }
            last = std::move(values);
        }
        lastSeen = water.GetRevision();
    };

    // --- Chunks that are added one after the other, next to ones with water ---
    const int32_t chunkSize = GetChunkSizeInCells(desc.Space);
    for (int32_t y = AreaFirst; y <= AreaLast; y += chunkSize)
    {
        for (int32_t x = AreaFirst; x <= AreaLast; x += chunkSize)
        {
            CreateChunk(water, CellToChunk(desc.Space, ColumnCoord{ x, y }), scene);
            check();
            Add(water, ColumnCoord{ x, y }, -100.0, 1.0f);
            water.Step();
            check();
        }
    }

    // --- Water under a bridge, too far away to change with the ground that is dug out below ---
    const ColumnCoord farBridge{ 20, 0 };
    CreateChunk(water, CellToChunk(desc.Space, farBridge), [](const ColumnCoord&) { return Column{ 4.0f, { Gap{ 0.0f, 3.0f } } }; });
    Add(water, farBridge, 0.0, 1.0f);
    water.Step();
    check();

    // --- The water runs, is dug out, and is drained away ---
    RunSteps(water, 10);
    check();
    const ColumnChunkCoord dug = CellToChunk(desc.Space, ColumnCoord{ 0, 1 });
    const ChunkGround ground = GetGround(desc.Space, dug, [](const ColumnCoord&) { return Column{}; });
    REQUIRE(water.SetGroundHeights(dug, ground.GroundHeights, ground.LowerLayers).IsSuccess());
    check();
    REQUIRE(water.Enqueue(SetWaterDrainCommand{ 0, WorldPos{ -8.0, -8.0, -100.0 }, WorldPos{ 8.0, 8.0, 100.0 } }).IsSuccess());
    const WorldPos farMin{ static_cast<double>(farBridge.X), 0.0, -100.0 };
    const WorldPos farMax{ farMin.X + chunkSize, static_cast<double>(chunkSize), 100.0 };
    REQUIRE(water.Enqueue(SetWaterDrainCommand{ 1, farMin, farMax }).IsSuccess());
    for (int32_t i = 0; i < 3; ++i)
    {
        water.Step();
        check();
    }
    REQUIRE(GetTotalDepth(water) == 0.0);
    REQUIRE(water.Enqueue(RemoveWaterDrainCommand{ 0 }).IsSuccess());
    REQUIRE(water.Enqueue(RemoveWaterDrainCommand{ 1 }).IsSuccess());

    // --- It comes back in one place ---
    Add(water, ColumnCoord{ -7, 1 }, 0.0, 10.0f);
    for (int32_t i = 0; i < 40; ++i)
    {
        water.Step();
        check();
    }
    CHECK(unchangedCount > 0);
    CHECK(unchangedWetCount > 0);
}

namespace
{
/** Everything that the surfaces of all chunks give. */
std::vector<float> ReadAllSurfaces(const Water& water)
{
    std::vector<float> values;
    const auto add = [&values](const HeightRange& heights) { values.insert(values.end(), { heights.Floor, heights.Ceiling }); };
    std::vector<HeightRange> heights(static_cast<std::size_t>(GetCellsPerChunk(water.GetSpace())));
    for (int32_t chunk = 0; chunk < water.GetChunkCount(); ++chunk)
    {
        water.ForEachLowerSurface(chunk, [&](std::span<const LowerWaterSurfaceColumn> columns) {
            for (const LowerWaterSurfaceColumn& column : columns)
            {
                values.insert(values.end(), { column.Level, column.Depth, column.Velocity.X, column.Velocity.Y });
                add(column.OtherHeights);
                add(column.OwnHeights);
            }
        });
        water.GetLowerSurfaceHeights(chunk, heights);
        std::ranges::for_each(heights, add);
    }
    return values;
}
} // namespace

TEST_CASE("The surfaces do not depend on when they were read before", "[water][layers][surface]")
{
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(1, 2, 3);
    const Scene scene = GENERATE(Scene(RandomLayers), Scene(Tunnel), Scene(Bridge));
    const ColumnCoord dug = GENERATE(ColumnCoord{ -3, 0 }, ColumnCoord{ 0, 1 }, ColumnCoord{ 6, 1 });
    CAPTURE(desc.Space.ChunkShift, dug);
    // The chunks are added one after the other next to ones with water, and then one is dug out
    const auto makeWater = [&](bool isReadBefore) {
        Water water = MakeWater(desc);
        const auto read = [&] {
            if (isReadBefore)
            {
                (void)ReadAllSurfaces(water);
            }
        };
        const int32_t chunkSize = GetChunkSizeInCells(desc.Space);
        for (int32_t y = AreaFirst; y <= AreaLast; y += chunkSize)
        {
            for (int32_t x = AreaFirst; x <= AreaLast; x += chunkSize)
            {
                CreateChunk(water, CellToChunk(desc.Space, ColumnCoord{ x, y }), scene);
                Add(water, ColumnCoord{ x, y }, -100.0, 4.0f);
                water.Step();
                read();
            }
        }
        const ColumnChunkCoord chunk = CellToChunk(desc.Space, dug);
        const ChunkGround ground = GetGround(desc.Space, chunk, [](const ColumnCoord&) { return Column{}; });
        REQUIRE(water.SetGroundHeights(chunk, ground.GroundHeights, ground.LowerLayers).IsSuccess());
        return water;
    };
    const Water water = makeWater(true);
    const std::vector<float> values = ReadAllSurfaces(water);
    CHECK(values == ReadAllSurfaces(makeWater(false)));
    // The same again, from what was kept
    CHECK(values == ReadAllSurfaces(water));
}

TEST_CASE("The surfaces can be read after the water was moved", "[water][layers][surface]")
{
    const auto makeWater = [] {
        Water water = MakeArea(ValidDesc, Tunnel);
        FillInFrontOfTunnel(water);
        RunSteps(water, 30);
        return water;
    };
    Water water = makeWater();
    const std::vector<float> values = ReadAllSurfaces(water);
    Water moved = std::move(water);
    CHECK(ReadAllSurfaces(moved) == values);

    // Over another one, whose own surfaces were read too
    Water assigned = MakeArea(ValidDesc, Bridge);
    (void)ReadAllSurfaces(assigned);
    assigned = std::move(moved);
    CHECK(ReadAllSurfaces(assigned) == values);
    ChangeGround(assigned, Bridge);
    Water expected = makeWater();
    ChangeGround(expected, Bridge);
    CHECK(ReadAllSurfaces(assigned) == ReadAllSurfaces(expected));
}

TEST_CASE("A new chunk can change the surfaces of a chunk that does not read it", "[water][layers][surface]")
{
    // A tunnel to open ground in the next chunk, and a bridge in the one after that
    const Scene scene = [](const ColumnCoord& column) {
        if (column.X < 0)
        {
            return column.Y == 1 ? Column{ 4.0f, { Gap{ 0.0f, 3.0f } } } : Column{ 4.0f, {} };
        }
        return column.X < 4 ? Column{} : Column{ 4.0f, { Gap{ 0.0f, 3.0f } } };
    };
    Water water = MakeWater(ValidDesc);
    CreateChunk(water, ColumnChunkCoord{ -1, 0 }, scene);
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, scene);
    Add(water, ColumnCoord{ -1, 1 }, 0.0, 10.0f);
    RunSteps(water, 10);

    // Near the exit of the tunnel, but only in front of the bridge
    const ColumnCoord column{ 1, 3 };
    const std::vector<LowerSurface> before = GetLowerSurfaces(water, ColumnCoord{ -1, 1 });
    REQUIRE(before.size() == 1);
    CHECK_FALSE(IsDrawnByOther(before[0].Get(column), -1.0f));
    const uint64_t lastSeen = water.GetRevision();

    CreateChunk(water, ColumnChunkCoord{ 1, 0 }, scene);
    const std::vector<LowerSurface> after = GetLowerSurfaces(water, ColumnCoord{ -1, 1 });
    REQUIRE(after.size() == 1);
    CHECK(IsDrawnByOther(after[0].Get(column), -1.0f));
    CHECK(water.GetLowerSurfaceRevision(0) > lastSeen);
}

TEST_CASE("The ground revision goes up when the ground is set", "[water][surface]")
{
    Water water = MakeArea(ValidDesc, Bridge);
    const uint64_t created = water.GetGroundRevision();
    CHECK(created == static_cast<uint64_t>(water.GetChunkCount()));
    water.Step();
    CHECK(water.GetGroundRevision() == created);
    ChangeGround(water, Tunnel);
    CHECK(water.GetGroundRevision() > created);
}

TEST_CASE("Setting the same ground again changes nothing", "[water][layers]")
{
    Water water = MakeArea(ValidDesc, Tunnel);
    Add(water, ColumnCoord{ -6, 0 }, 0.0, 100.0f);
    RunSteps(water, 60); // Still flowing in
    const uint64_t groundRevision = water.GetGroundRevision();
    const uint64_t revision = water.GetRevision();
    ChangeGround(water, Tunnel);
    CHECK(water.GetGroundRevision() == groundRevision);
    CHECK(water.GetRevision() == revision);

    // Only the lower layers are different
    ChangeGround(water, [](const ColumnCoord& column) {
        Column changed = Tunnel(column);
        for (Gap& gap : changed.LowerGaps)
        {
            gap.Ceiling -= 0.5f;
        }
        return changed;
    });
    CHECK(water.GetGroundRevision() > groundRevision);
    CHECK(water.GetRevision() > revision);
}

TEST_CASE("Surfaces of chunks next to each other have the same values where they meet", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, Tunnel);
    Add(water, ColumnCoord{ -6, 0 }, 0.0, 100.0f);
    RunSteps(water, 60); // Still flowing in

    const std::vector<LowerSurface> before = GetLowerSurfaces(water, ColumnCoord{ -1, 1 });
    const std::vector<LowerSurface> next = GetLowerSurfaces(water, ColumnCoord{ 0, 1 });
    REQUIRE(before.size() == 1);
    REQUIRE(next.size() == 1);
    for (int32_t x = -2; x <= 2; ++x)
    {
        const ColumnCoord column{ x, 1 };
        CAPTURE(column);
        CHECK(before[0].Get(column).Level == next[0].Get(column).Level);
        CHECK(before[0].Get(column).Depth == next[0].Get(column).Depth);
        CHECK(before[0].Get(column).Velocity == next[0].Get(column).Velocity);
        // By the one whose chunk the column is in
        CHECK(IsDrawnByOther(before[0].Get(column), before[0].Get(column).Level) == (x >= 0));
        CHECK(IsDrawnByOther(next[0].Get(column), next[0].Get(column).Level) == (x < 0));
    }
}

TEST_CASE("A surface goes away when the ground over it is removed", "[water][layers][surface]")
{
    Water water = MakeArea(ValidDesc, Bridge);
    Add(water, ColumnCoord{ -6, 0 }, 0.0, 256.0f);
    RunSteps(water, 3000);
    REQUIRE(GetLowerSurfaces(water, ColumnCoord{ 0, 0 }).size() == 1);

    ChangeGround(water, [](const ColumnCoord&) { return Column{}; });
    CHECK(GetLowerSurfaces(water, ColumnCoord{ 0, 0 }).empty());
}

TEST_CASE("Water that rests under a bridge moves again like water that never rested", "[water][layers][rest]")
{
    const auto makeCalm = [](double restFlow) {
        WaterDesc desc = ValidDesc;
        desc.RestFlow = restFlow;
        Water water = MakeArea(desc, Bridge);
        Add(water, ColumnCoord{ -6, 0 }, 0.0, 256.0f);
        RunSteps(water, 3000);
        return water;
    };
    Water resting = makeCalm(1e-5);
    Water reference = makeCalm(0.0);
    for (int32_t i = 0; i < resting.GetChunkCount(); ++i)
    {
        REQUIRE(resting.GetChunkRevision(i) < resting.GetRevision());
        REQUIRE(resting.GetLowerSurfaceRevision(i) < resting.GetRevision());
    }

    // On both sides of the bridge, and under it
    const int32_t addedX = GENERATE(-6, 0, 6);
    CAPTURE(addedX);
    for (Water* water : { &resting, &reference })
    {
        Add(*water, ColumnCoord{ addedX, 0 }, 0.0, 30.0f);
    }
    for (int32_t i = 0; i < 300; ++i)
    {
        resting.Step();
        reference.Step();
        const std::vector<float> depths = GetDepths(resting);
        const std::vector<float> expected = GetDepths(reference);
        for (std::size_t layer = 0; layer < depths.size(); ++layer)
        {
            CAPTURE(i, layer);
            REQUIRE(depths[layer] == Approx(expected[layer]).margin(0.001));
        }
    }
    RunSteps(resting, 3000);
    CHECK(GetTotalDepth(resting) == Approx(286.0).epsilon(VolumeTolerance));
}

TEST_CASE("A waterfall is given once for each column along an edge, in every direction and for every chunk size", "[water][layers][waterfall]")
{
    constexpr float EdgeHeight = 3.0f;
    const int32_t axis = GENERATE(fudo::core::AxisX, fudo::core::AxisY);
    const int32_t delta = GENERATE(1, -1);
    WaterDesc desc = ValidDesc;
    desc.Space.ChunkShift = GENERATE(0, 2, 3);
    CAPTURE(axis, delta, desc.Space.ChunkShift);

    // High ground on the side that the water comes from, and low ground from the middle of the area on
    const auto isHigh = [&](const ColumnCoord& column) { return delta > 0 ? column[axis] < 0 : column[axis] >= 0; };
    Water water = MakeArea(desc, [&](const ColumnCoord& column) { return Column{ isHigh(column) ? EdgeHeight : 0.0f, {} }; });
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) {
        if (isHigh(column))
        {
            Add(water, column, 0.0, 1.0f);
        }
    });
    CHECK(GetWaterfalls(water, 0.0f).empty());
    RunSteps(water, 10);

    const std::vector<Waterfall> waterfalls = GetWaterfalls(water, 1.0f);
    REQUIRE(waterfalls.size() == static_cast<std::size_t>(AreaLast - AreaFirst + 1));
    for (const Waterfall& waterfall : waterfalls)
    {
        CHECK(waterfall.Column[axis] == (delta > 0 ? -1 : 0));
        CHECK(waterfall.Direction.Axis == axis);
        CHECK(waterfall.Direction.Delta == delta);
        CHECK(waterfall.EdgeHeight == EdgeHeight);
        // The edge is at 0 along the axis, and in the middle of the column across it
        const WorldPos edge = GetEdgeCenter(desc.Space, waterfall);
        const int32_t acrossAxis = axis == fudo::core::AxisX ? fudo::core::AxisY : fudo::core::AxisX;
        CHECK(edge[axis] == 0.0);
        CHECK(edge[acrossAxis] == waterfall.Column[acrossAxis] + 0.5);
        CHECK(edge.Z == EdgeHeight);
        CHECK(waterfall.Depth == water.GetDepth(waterfall.Column));
        CHECK(waterfall.LowerLevel == water.GetDepth(*TryStep(waterfall.Column, waterfall.Direction)));
        CHECK(waterfall.Flow > 0.0f);
        CHECK(waterfall.Speed == Approx(waterfall.Flow / waterfall.Depth));
    }
}

TEST_CASE("Water falls only where the water below is far enough under the edge", "[water][layers][waterfall]")
{
    constexpr float EdgeHeight = 2.0f;
    Water water = MakeArea(ValidDesc, [](const ColumnCoord& column) { return Column{ column.X < 0 ? EdgeHeight : 0.0f, {} }; });
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, 1.0f); });
    water.Step();

    // The water below is about 1 m deep, so it is about 1 m under the edge
    CHECK_FALSE(GetWaterfalls(water, 0.5f).empty());
    CHECK(GetWaterfalls(water, 1.5f).empty());
    CHECK(GetWaterfalls(water, std::numeric_limits<float>::quiet_NaN()).empty());

    // Above the edge, the water still flows over it, but it does not fall, also not for a drop below 0
    fudo::core::ForEachColumnInBox(Area, [&](const ColumnCoord& column) { Add(water, column, 0.0, column.X < 0 ? 3.0f : 1.5f); });
    water.Step();
    CHECK(GetWaterfalls(water, 0.0f).empty());
    CHECK(GetWaterfalls(water, -10.0f).empty());
}

TEST_CASE("Water falls out of a tunnel in a cliff, and over an edge into a cave", "[water][layers][waterfall]")
{
    constexpr float EdgeHeight = 3.0f;
    constexpr float TunnelHeight = 2.0f;
    const bool isOutOfTunnel = GENERATE(true, false);
    CAPTURE(isOutOfTunnel);
    Water water = MakeArea(ValidDesc, [&](const ColumnCoord& column) {
        if (isOutOfTunnel)
        {
            return column.X < 0 ? Column{ 20.0f, { Gap{ EdgeHeight, EdgeHeight + TunnelHeight } } } : Column{};
        }
        return column.X < 0 ? Column{ EdgeHeight, {} } : Column{ 20.0f, { Gap{ 0.0f, 10.0f } } };
    });
    // More than the height of the tunnel, so its water is under pressure
    constexpr float AddedDepth = 6.0f;
    fudo::core::ForEachColumnInBox(
        ColumnBox{ Area.Min, ColumnCoord{ -1, AreaLast } }, [&](const ColumnCoord& column) { Add(water, column, EdgeHeight, AddedDepth); });
    water.Step();

    const std::vector<Waterfall> waterfalls = GetWaterfalls(water, 1.0f);
    REQUIRE(waterfalls.size() == static_cast<std::size_t>(AreaLast - AreaFirst + 1));
    for (const Waterfall& waterfall : waterfalls)
    {
        const float upperDepth = GetLayers(water, waterfall.Column).back().Depth;
        REQUIRE(upperDepth > TunnelHeight);
        CHECK(waterfall.Column.X == -1);
        CHECK(waterfall.EdgeHeight == EdgeHeight);
        CHECK(waterfall.Depth == (isOutOfTunnel ? TunnelHeight : upperDepth));
        CHECK(waterfall.LowerLevel == GetLayers(water, ColumnCoord{ 0, waterfall.Column.Y }).back().Depth);
        CHECK(waterfall.Flow > 0.0f);
    }
}
