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
#include <random>
#include <utility>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "Support/Gravity.h"
#include "Support/Steps.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/water/WaterCommand.h"
#include "fudo/sim/water/WaterLayer.h"

using Catch::Approx;
using fudo::core::ColumnBox;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnCoord;
using fudo::core::ColumnSpace;
using fudo::core::ErrorCode;
using fudo::core::Result;
using fudo::core::WorldPos;
using fudo::sim::AddWaterCommand;
using fudo::sim::LowerWaterLayer;
using fudo::sim::MaxGroundHeight;
using fudo::sim::Water;
using fudo::sim::WaterDesc;
using fudo::sim::WaterLayer;
using fudo::sim::WaterVelocity;
using fudo::tests::EarthGravity;
using fudo::tests::RunSteps;

namespace
{
/** 1 m columns, 4 per chunk side. */
constexpr WaterDesc ValidDesc{ ColumnSpace{ 1.0, 2 }, 1.0 / 30.0, 1.0, 0.5 };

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

void CreateChunk(Water& water, const ColumnChunkCoord& chunk, const Scene& scene)
{
    const ColumnSpace& space = water.GetSpace();
    std::vector<float> ground;
    std::vector<LowerWaterLayer> layers;
    for (int32_t i = 0; i < GetCellsPerChunk(space); ++i)
    {
        const Column column = scene(ChunkToCell(space, chunk) + IndexToLocal(space, i));
        ground.push_back(column.GroundHeight);
        for (const Gap& gap : column.LowerGaps)
        {
            layers.push_back(LowerWaterLayer{ i, gap.Floor, gap.Ceiling });
        }
    }
    REQUIRE(water.CreateChunk(chunk, ground, layers).IsSuccess());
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
} // namespace

TEST_CASE("Water flows under a bridge and leaves its deck dry", "[sim][water][layers]")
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

TEST_CASE("Water above a bridge flows over it too, and stands at one level", "[sim][water][layers]")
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

TEST_CASE("Water rises to the same level on the other side of a tunnel that goes down and up again", "[sim][water][layers]")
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

TEST_CASE("Layers that are not open to each other are not joined", "[sim][water][layers]")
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

TEST_CASE("A tunnel does not change the water over it that it is not joined to", "[sim][water][layers]")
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

TEST_CASE("The amount of water in all layers does not change and no depth is below 0", "[sim][water][layers]")
{
    Water water = MakeArea(ValidDesc, RandomLayers);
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

TEST_CASE("The water in the layers does not depend on how the area is divided into chunks", "[sim][water][layers]")
{
    const auto run = [](int32_t chunkShift, bool reverseChunks) {
        WaterDesc desc = ValidDesc;
        desc.Space.ChunkShift = chunkShift;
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

TEST_CASE("Water in many joined layers stays calm up to the longest step that is allowed", "[sim][water][layers]")
{
    // Every other column is open, and the ones between have floors at every 2 m, so each open layer has 4 pipes on each side.
    // All of them are under water, so all the pipes carry waves
    constexpr float Level = 9.0f;
    const Scene scene = [](const ColumnCoord& column) {
        return (column.X + column.Y) % 2 == 0 ? Column{} : Column{ 6.0f, { Gap{ 4.0f, 5.0f }, Gap{ 2.0f, 3.0f }, Gap{ 0.0f, 1.0f } } };
    };
    WaterDesc desc = ValidDesc;
    desc.FlowDamping = GENERATE(0.0, 2.0);
    CAPTURE(desc.FlowDamping);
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

TEST_CASE("Added water goes to the lowest layer whose ceiling is above it", "[sim][water][layers]")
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

TEST_CASE("The velocity points through the bridge, also in the open water next to it", "[sim][water][layers]")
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

TEST_CASE("Water flows through a tunnel into a chunk that is added later", "[sim][water][layers]")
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

TEST_CASE("Changing the ground heights keeps the lower layers and their flows", "[sim][water][layers]")
{
    const auto run = [](bool setsHeights) {
        Water water = MakeArea(ValidDesc, Bridge);
        Add(water, ColumnCoord{ -6, 0 }, 0.0, 400.0f);
        RunSteps(water, 50);
        if (setsHeights)
        {
            for (int32_t i = 0; i < water.GetChunkCount(); ++i)
            {
                const auto view = water.GetGroundHeightView(i);
                std::vector<float> heights;
                for (int32_t index = 0; index < GetCellsPerChunk(ValidDesc.Space); ++index)
                {
                    heights.push_back(
                        *water.TryGetGroundHeight(ChunkToCell(ValidDesc.Space, view.GetCoord()) + IndexToLocal(ValidDesc.Space, index)));
                }
                REQUIRE(water.SetGroundHeights(view.GetCoord(), heights).IsSuccess());
            }
        }
        RunSteps(water, 50);
        return GetDepths(water);
    };
    // The same heights change nothing at all
    CHECK(run(true) == run(false));

    // Ground that is dug down to the height of the tunnel lets the water in
    Water water = MakeWater(ValidDesc);
    const Scene scene = [](const ColumnCoord& column) { return column.X == 0 ? Column{} : Column{ 0.0f, { Gap{ -3.0f, -2.0f } } }; };
    CreateChunk(water, ColumnChunkCoord{ 0, 0 }, scene);
    fudo::core::ForEachColumnInBox(
        ColumnBox{ ColumnCoord{ 0, 0 }, ColumnCoord{ 3, 3 } }, [&](const ColumnCoord& column) { Add(water, column, 0.0, 0.25f); });
    RunSteps(water, 100);
    CHECK(GetLayers(water, ColumnCoord{ 1, 0 })[1].Depth == 0.0f);
    std::vector<float> heights(static_cast<std::size_t>(GetCellsPerChunk(ValidDesc.Space)), 0.0f);
    heights[0] = -3.0f;
    REQUIRE(water.SetGroundHeights(ColumnChunkCoord{ 0, 0 }, heights).IsSuccess());
    RunSteps(water, 2000);
    CHECK(GetLayers(water, ColumnCoord{ 3, 3 })[1].Depth > 0.1f);

    // It cannot go through a lower layer
    heights[1] = -2.5f;
    CHECK(water.SetGroundHeights(ColumnChunkCoord{ 0, 0 }, heights).GetError().Code == ErrorCode::InvalidArgument);
    CHECK(*water.TryGetGroundHeight(ColumnCoord{ 1, 0 }) == 0.0f);
}

TEST_CASE("Wrong lower layers are rejected and create nothing", "[sim][water][layers]")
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
        std::vector{ LowerWaterLayer{ 0, -2.0f * MaxGroundHeight, -1.0f } });
    Water water = MakeWater(ValidDesc);
    CHECK(water.CreateChunk(ColumnChunkCoord{ 0, 0 }, ground, layers).GetError().Code == ErrorCode::InvalidArgument);
    CHECK(water.GetChunkCount() == 0);
    CHECK(GetLayers(water, ColumnCoord{ 0, 0 }).empty());
}

TEST_CASE("Layers at the ends of the range of chunk coordinates have no neighbor past them", "[sim][water][layers]")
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
