// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "Support/Gravity.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/water/WaterCommand.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Serialization.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

// The water in a world, and how it follows the terrain

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnCoord;
using fudo::core::ColumnSpace;
using fudo::core::EmptyMaterialId;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::MaterialDef;
using fudo::core::MaterialId;
using fudo::core::WorldPos;
using fudo::sim::AddWaterCommand;
using fudo::sim::Water;
using fudo::sim::WaterDesc;
using fudo::terrain::FillBoxCommand;
using fudo::terrain::SetMaterialCommand;
using fudo::terrain::TerrainDesc;
using fudo::tests::EarthGravity;
using fudo::world::WaterAreaDesc;
using fudo::world::World;
using fudo::world::WorldDesc;

namespace
{
constexpr MaterialId Stone = 1;
constexpr MaterialId Leaves = 2; // Not solid

constexpr MaterialDef Materials[] = {
    { Stone, "Stone", true },
    { Leaves, "Leaves", false },
};

constexpr double CellSize = 0.5;
constexpr float CellHeight = 0.5f;
constexpr float FloorHeight = -2.0f;
constexpr TerrainDesc TerrainSettings{ GridSpace{ CellSize, 2 }, 64 };
constexpr WaterDesc WaterSettings{ ColumnSpace{ CellSize, 2 }, 1.0 / 30.0, 1.0, 0.5 };

// 4 x 4 chunks of 4 x 4 columns
constexpr WaterAreaDesc Area{ ColumnChunkCoord{ -2, -2 }, ColumnChunkCoord{ 1, 1 }, FloorHeight };
constexpr int32_t FirstColumn = -8;
constexpr int32_t LastColumn = 7;

/** The Z of the first cell above FloorHeight. */
constexpr int32_t FloorCell = -4;

WorldDesc MakeDesc(const TerrainDesc* terrain, const WaterDesc* water, const WaterAreaDesc& area = Area)
{
    WorldDesc desc;
    desc.EmptyMaterial = MaterialDef{ EmptyMaterialId, "Air", false };
    desc.Materials = Materials;
    desc.Terrain = terrain;
    desc.StepSeconds = WaterSettings.StepSeconds;
    desc.Water = water;
    desc.WaterArea = area;
    desc.Gravity = EarthGravity;
    return desc;
}

World MakeWorld(const WorldDesc& desc)
{
    fudo::core::Result<World> world = World::Create(desc);
    REQUIRE(world.HasValue());
    return std::move(*world);
}

void Fill(World& world, const CellCoord& min, const CellCoord& max, MaterialId material)
{
    REQUIRE(world.Enqueue(FillBoxCommand{ CellBox{ min, max }, material }).IsSuccess());
}

void Dig(World& world, const CellCoord& min, const CellCoord& max)
{
    Fill(world, min, max, EmptyMaterialId);
}

void AddWater(World& world, const ColumnCoord& column, float volume)
{
    const WorldPos pos{ (column.X + 0.5) * CellSize, (column.Y + 0.5) * CellSize, 0.0 };
    REQUIRE(world.Enqueue(AddWaterCommand{ pos, volume }).IsSuccess());
}

/** Adds the volume spread evenly over the columns on the left of X = 0, so it does not splash over a wall there. */
void AddWaterOnLeft(World& world, float volume)
{
    constexpr int32_t ColumnCount = -FirstColumn * (LastColumn - FirstColumn + 1);
    for (int32_t y = FirstColumn; y <= LastColumn; ++y)
    {
        for (int32_t x = FirstColumn; x < 0; ++x)
        {
            AddWater(world, ColumnCoord{ x, y }, volume / static_cast<float>(ColumnCount));
        }
    }
}

void RunSteps(World& world, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
    {
        world.Step();
    }
}

float GetGround(const World& world, const ColumnCoord& column)
{
    const float* height = world.GetWater()->TryGetGroundHeight(column);
    REQUIRE(height != nullptr);
    return *height;
}

/** The amount of water in the columns whose X is from firstX to lastX (m^3). */
double GetVolume(const World& world, int32_t firstX, int32_t lastX)
{
    double depths = 0.0;
    for (int32_t y = FirstColumn; y <= LastColumn; ++y)
    {
        for (int32_t x = firstX; x <= lastX; ++x)
        {
            depths += static_cast<double>(world.GetWater()->GetDepth(ColumnCoord{ x, y }));
        }
    }
    return depths * CellSize * CellSize;
}
} // namespace

TEST_CASE("A world has water only if its desc asks for it", "[world][water]")
{
    SECTION("Without water")
    {
        World world = MakeWorld(MakeDesc(&TerrainSettings, nullptr));
        CHECK(world.GetWater() == nullptr);

        const fudo::core::ValidationResult result = world.Enqueue(AddWaterCommand{ WorldPos{}, 1.0f });
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
        world.Step();
    }
    SECTION("With water and no terrain, the ground is the floor of the area")
    {
        World world = MakeWorld(MakeDesc(nullptr, &WaterSettings));
        CHECK(GetGround(world, ColumnCoord{ FirstColumn, FirstColumn }) == FloorHeight);
        CHECK(GetGround(world, ColumnCoord{ LastColumn, LastColumn }) == FloorHeight);
        CHECK(world.GetWater()->TryGetGroundHeight(ColumnCoord{ FirstColumn - 1, 0 }) == nullptr);
        CHECK(world.GetWater()->TryGetGroundHeight(ColumnCoord{ 0, LastColumn + 1 }) == nullptr);

        AddWater(world, ColumnCoord{ 0, 0 }, 1.0f);
        CHECK(GetVolume(world, FirstColumn, LastColumn) == 0.0);
        world.Step();
        CHECK(GetVolume(world, FirstColumn, LastColumn) == Catch::Approx(1.0));
    }
}

TEST_CASE("Water cannot be added outside the area", "[world][water]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings));
    const fudo::core::ValidationResult result = world.Enqueue(AddWaterCommand{ WorldPos{ 100.0, 0.0, 0.0 }, 1.0f });
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::OutOfRange);
}

TEST_CASE("Create fails for invalid water", "[world][water]")
{
    TerrainDesc terrain = TerrainSettings;
    WaterDesc water = WaterSettings;
    WaterAreaDesc area = Area;
    const int32_t lastChunk = std::numeric_limits<int32_t>::max() >> WaterSettings.Space.ChunkShift;

    SECTION("A water desc whose values were never set")
    {
        water = WaterDesc{};
    }
    SECTION("An area that was never set")
    {
        area = WaterAreaDesc{};
    }
    SECTION("An area that is empty only along Y")
    {
        area.MaxChunk.Y = area.MinChunk.Y - 1;
    }
    SECTION("An area outside the columns of the water")
    {
        area.MinChunk = area.MaxChunk = ColumnChunkCoord{ 0, lastChunk + 1 };
    }
    SECTION("A floor that is not a number")
    {
        area.FloorHeight = std::numeric_limits<float>::quiet_NaN();
    }
    SECTION("Water that is finer than the terrain")
    {
        terrain.Space.CellSize = 2.0 * CellSize;
    }
    SECTION("An area outside the cells of the terrain")
    {
        // The last chunk of 1 m columns exists, but is twice as far as the 0.5 m cells reach
        water.Space.CellSize = 2.0 * CellSize;
        area.MinChunk = area.MaxChunk = ColumnChunkCoord{ lastChunk, 0 };
        CHECK(World::Create(MakeDesc(nullptr, &water, area)).HasValue());
    }

    const fudo::core::Result<World> world = World::Create(MakeDesc(&terrain, &water, area));
    REQUIRE(world.HasError());
    CHECK(world.GetError().Code == ErrorCode::InvalidArgument);
}

TEST_CASE("The world gives its gravity to the water", "[world][water]")
{
    WorldDesc desc = MakeDesc(&TerrainSettings, &WaterSettings);
    SECTION("No gravity")
    {
        desc.Gravity = 0.0;
    }
    SECTION("Gravity too strong for the step of the water")
    {
        // Waves are faster with stronger gravity, and cross more than a column in one step
        desc.Gravity = 100.0 * EarthGravity;
    }
    const fudo::core::Result<World> world = World::Create(desc);
    REQUIRE(world.HasError());
    CHECK(world.GetError().Code == ErrorCode::InvalidArgument);

    // A world without anything that uses gravity does not need one
    WorldDesc withoutWater = MakeDesc(&TerrainSettings, nullptr);
    withoutWater.Gravity = 0.0;
    CHECK(World::Create(withoutWater).HasValue());
}

TEST_CASE("The area can reach the last cells of the terrain", "[world][water]")
{
    const int32_t lastCell = std::numeric_limits<int32_t>::max();
    const int32_t firstCell = std::numeric_limits<int32_t>::min();
    const int32_t cell = GENERATE_COPY(firstCell, lastCell);
    const int32_t chunk = cell >> WaterSettings.Space.ChunkShift;
    const WaterAreaDesc area{ ColumnChunkCoord{ chunk, chunk }, ColumnChunkCoord{ chunk, chunk }, FloorHeight };
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings, area));

    REQUIRE(world.Enqueue(SetMaterialCommand{ CellCoord{ cell, cell, 0 }, Stone }).IsSuccess());
    world.Step();
    CHECK(GetGround(world, ColumnCoord{ cell, cell }) == CellHeight);
}

TEST_CASE("The ground of the water is the top of the highest solid cell", "[world][water]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings));
    const ColumnCoord column{ -3, 2 };
    const auto setCell = [&](int32_t z, MaterialId material) {
        REQUIRE(world.Enqueue(SetMaterialCommand{ CellCoord{ column.X, column.Y, z }, material }).IsSuccess());
        world.Step();
    };

    setCell(0, Stone);
    CHECK(GetGround(world, column) == CellHeight);
    CHECK(GetGround(world, ColumnCoord{ column.X + 1, column.Y }) == FloorHeight);

    // In a chunk far above, with no chunks between
    setCell(100, Stone);
    CHECK(GetGround(world, column) == 101.0f * CellHeight);

    // A change under the highest cell (digging a tunnel) changes nothing
    setCell(0, EmptyMaterialId);
    CHECK(GetGround(world, column) == 101.0f * CellHeight);
    setCell(0, Stone);

    // A material that is not a wall for fluids is not ground
    setCell(100, Leaves);
    CHECK(GetGround(world, column) == CellHeight);

    // Dug away completely: the floor of the area
    setCell(0, EmptyMaterialId);
    CHECK(GetGround(world, column) == FloorHeight);

    // Solid cells below the floor do not count
    setCell(FloorCell - 1, Stone);
    CHECK(GetGround(world, column) == FloorHeight);
    setCell(FloorCell, Stone);
    CHECK(GetGround(world, column) == FloorHeight + CellHeight);
}

TEST_CASE("Terrain above the limit of the water is ground at the limit", "[world][water]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings));
    REQUIRE(world.Enqueue(SetMaterialCommand{ CellCoord{ 0, 0, std::numeric_limits<int32_t>::max() }, Stone }).IsSuccess());
    world.Step();
    CHECK(GetGround(world, ColumnCoord{ 0, 0 }) == fudo::sim::MaxGroundHeight);
}

TEST_CASE("The ground heights match the terrain for any sizes of the cells and chunks", "[world][water]")
{
    const int32_t terrainChunkShift = GENERATE(0, 2, 4);
    const int32_t waterChunkShift = GENERATE(0, 2, 4);
    const int32_t columnShift = GENERATE(0, 1, 2);       // Water columns of 1, 2 and 4 cells
    const int32_t maxTrackedChunks = GENERATE(1, 10000); // With 1, WaterGroundUpdater has to rebuild everything
    CAPTURE(terrainChunkShift, waterChunkShift, columnShift, maxTrackedChunks);

    const int32_t cellsPerColumn = 1 << columnShift;
    const TerrainDesc terrain{ GridSpace{ CellSize, terrainChunkShift }, maxTrackedChunks };
    WaterDesc water = WaterSettings;
    water.Space = ColumnSpace{ CellSize * cellsPerColumn, waterChunkShift };
    // Not symmetric, so swapping X and Y somewhere is found
    const WaterAreaDesc area{ ColumnChunkCoord{ -2, -1 }, ColumnChunkCoord{ 0, 2 }, FloorHeight };
    World world = MakeWorld(MakeDesc(&terrain, &water, area));

    const int32_t columnsPerChunk = 1 << waterChunkShift;
    const ColumnCoord firstColumn{ area.MinChunk.X * columnsPerChunk, area.MinChunk.Y * columnsPerChunk };
    const ColumnCoord lastColumn{ (area.MaxChunk.X + 1) * columnsPerChunk - 1, (area.MaxChunk.Y + 1) * columnsPerChunk - 1 };
    constexpr int32_t TopCell = 12;

    const auto checkAll = [&] {
        int32_t wrongCount = 0;
        for (int32_t y = firstColumn.Y; y <= lastColumn.Y; ++y)
        {
            for (int32_t x = firstColumn.X; x <= lastColumn.X; ++x)
            {
                // The slow and simple way: look at every cell of the column
                float expected = FloorHeight;
                for (int32_t cellY = y * cellsPerColumn; cellY < (y + 1) * cellsPerColumn; ++cellY)
                {
                    for (int32_t cellX = x * cellsPerColumn; cellX < (x + 1) * cellsPerColumn; ++cellX)
                    {
                        for (int32_t z = FloorCell; z <= TopCell; ++z)
                        {
                            if (world.GetTerrain()->GetMaterial(CellCoord{ cellX, cellY, z }) == Stone)
                            {
                                expected = std::max(expected, static_cast<float>(z + 1) * CellHeight);
                            }
                        }
                    }
                }
                wrongCount += GetGround(world, ColumnCoord{ x, y }) != expected ? 1 : 0;
            }
        }
        CHECK(wrongCount == 0);
    };

    // Boxes at positions without a pattern, also across the edges of the area, placed and dug over several steps
    uint32_t random = 12345;
    const auto pick = [&random](int32_t min, int32_t max) {
        random = random * 1664525u + 1013904223u;
        return min + static_cast<int32_t>((random >> 8) % static_cast<uint32_t>(max - min + 1));
    };
    for (int32_t step = 0; step < 4; ++step)
    {
        for (int32_t i = 0; i < 6; ++i)
        {
            const CellCoord min{
                pick(firstColumn.X * cellsPerColumn - 3, lastColumn.X * cellsPerColumn),
                pick(firstColumn.Y * cellsPerColumn - 3, lastColumn.Y * cellsPerColumn),
                pick(FloorCell - 3, TopCell - 3),
            };
            const CellCoord max = min + CellCoord{ pick(0, 5), pick(0, 5), pick(0, 3) };
            Fill(world, min, max, i % 3 == 2 ? EmptyMaterialId : Stone);
        }
        world.Step();
        checkAll();
    }
}

TEST_CASE("Digging through a wall lets the water flow in", "[world][water]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings));
    // Flat ground at 0 m, and a wall of one cell across the area
    Fill(world, CellCoord{ FirstColumn, FirstColumn, FloorCell }, CellCoord{ LastColumn, LastColumn, -1 }, Stone);
    Fill(world, CellCoord{ 0, FirstColumn, 0 }, CellCoord{ 0, LastColumn, 3 }, Stone);
    constexpr float Volume = 16.0f;
    AddWaterOnLeft(world, Volume);

    RunSteps(world, 300);
    CHECK(GetVolume(world, FirstColumn, -1) == Catch::Approx(Volume));
    CHECK(GetVolume(world, 0, LastColumn) == 0.0);

    Dig(world, CellCoord{ 0, 0, 0 }, CellCoord{ 0, 0, 3 });
    RunSteps(world, 3000);
    CHECK(GetVolume(world, FirstColumn, LastColumn) == Catch::Approx(Volume));
    // The water levels become the same, so the sides share the water by their size (8 and 7 of the columns along X)
    CHECK(GetVolume(world, 1, LastColumn) == Catch::Approx(Volume * 7.0 / 15.0).epsilon(0.02));
}

TEST_CASE("Water collects in a hole that is dug next to it", "[world][water]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings));
    Fill(world, CellCoord{ FirstColumn, FirstColumn, FloorCell }, CellCoord{ LastColumn, LastColumn, -1 }, Stone);
    constexpr float Volume = 2.0f;
    AddWater(world, ColumnCoord{ -6, -6 }, Volume);
    RunSteps(world, 1000);
    REQUIRE(GetVolume(world, 2, 5) < 0.5 * Volume);

    // Big enough for all the water: 4 x 4 columns, 1.5 m deep
    Dig(world, CellCoord{ 2, 2, -3 }, CellCoord{ 5, 5, -1 });
    RunSteps(world, 5000);
    CHECK(GetVolume(world, 2, 5) > 0.95 * Volume);
    CHECK(GetVolume(world, FirstColumn, LastColumn) == Catch::Approx(Volume));
    CHECK(world.GetWater()->IsUnderwater(WorldPos{ 1.75, 1.75, -1.4 }));
}

TEST_CASE("A wall placed in the terrain holds the water back", "[world][water]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings));
    Fill(world, CellCoord{ FirstColumn, FirstColumn, FloorCell }, CellCoord{ LastColumn, LastColumn, -1 }, Stone);
    Fill(world, CellCoord{ 0, FirstColumn, 0 }, CellCoord{ 0, LastColumn, 3 }, Stone);
    // In the same step as the water, so the wall is there before the water moves
    AddWaterOnLeft(world, 16.0f);
    world.Step();
    CHECK(GetVolume(world, 0, LastColumn) == 0.0);
    RunSteps(world, 300);
    CHECK(GetVolume(world, 0, LastColumn) == 0.0);
}

TEST_CASE("Terrain placed on water lifts the water and keeps its amount", "[world][water]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings));
    AddWater(world, ColumnCoord{ 0, 0 }, 8.0f);
    RunSteps(world, 1000);

    Fill(world, CellCoord{ -2, -2, FloorCell }, CellCoord{ 1, 1, 0 }, Stone);
    RunSteps(world, 3000);
    CHECK(GetVolume(world, FirstColumn, LastColumn) == Catch::Approx(8.0));
    // It ran down from the block
    CHECK(world.GetWater()->GetDepth(ColumnCoord{ 0, 0 }) < 0.01f);
}

TEST_CASE("The same edits give exactly the same water", "[world][water]")
{
    const auto run = [] {
        World world = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings));
        Fill(world, CellCoord{ FirstColumn, FirstColumn, FloorCell }, CellCoord{ LastColumn, LastColumn, -1 }, Stone);
        AddWater(world, ColumnCoord{ 3, -5 }, 5.0f);
        RunSteps(world, 50);
        Dig(world, CellCoord{ -3, -3, -3 }, CellCoord{ 2, 1, -1 });
        RunSteps(world, 50);
        return world;
    };
    const World a = run();
    const World b = run();
    bool isSame = true;
    for (int32_t y = FirstColumn; y <= LastColumn; ++y)
    {
        for (int32_t x = FirstColumn; x <= LastColumn; ++x)
        {
            isSame = isSame && a.GetWater()->GetDepth(ColumnCoord{ x, y }) == b.GetWater()->GetDepth(ColumnCoord{ x, y });
        }
    }
    CHECK(isSame);
}

TEST_CASE("The water keeps following the terrain after the world is moved", "[world][water]")
{
    World source = MakeWorld(MakeDesc(&TerrainSettings, &WaterSettings));
    const Water* water = source.GetWater();
    World world = MakeWorld(MakeDesc(nullptr, nullptr));
    world = std::move(source);
    CHECK(world.GetWater() == water);

    Fill(world, CellCoord{ 0, 0, 0 }, CellCoord{ 0, 0, 0 }, Stone);
    world.Step();
    CHECK(*water->TryGetGroundHeight(ColumnCoord{ 0, 0 }) == CellHeight);
}

TEST_CASE("A world that starts with a stored terrain has the same ground under its water", "[world][water]")
{
    WorldDesc desc = MakeDesc(&TerrainSettings, &WaterSettings);
    World original = MakeWorld(desc);
    Fill(original, CellCoord{ FirstColumn, FirstColumn, FloorCell }, CellCoord{ LastColumn, 0, 2 }, Stone);
    original.Step();
    std::vector<std::byte> data(fudo::terrain::GetSerializedSize(*original.GetTerrain()));
    fudo::terrain::Serialize(*original.GetTerrain(), data);

    desc.TerrainData = data;
    World world = MakeWorld(desc);
    world.Step();
    for (int32_t y = FirstColumn; y <= LastColumn; ++y)
    {
        const ColumnCoord column{ 0, y };
        CAPTURE(column);
        CHECK(GetGround(world, column) == GetGround(original, column));
    }
}

TEST_CASE("Create fails for terrain data that cannot be used", "[world]")
{
    const std::byte data[] = { std::byte{ 1 } };
    WorldDesc desc = MakeDesc(&TerrainSettings, nullptr);
    desc.TerrainData = data;
    const fudo::core::Result<World> world = World::Create(desc);
    REQUIRE(world.HasError());
    CHECK(world.GetError().Code == ErrorCode::InvalidData);
}
