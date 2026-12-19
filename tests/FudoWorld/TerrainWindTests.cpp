// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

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
#include "fudo/core/space/GridOverlap.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindCommand.h"
#include "fudo/sim/wind/WindVelocity.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Serialization.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

// The wind in a world, and how the terrain blocks it

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnSpace;
using fudo::core::EmptyMaterialId;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::MaterialDef;
using fudo::core::MaterialId;
using fudo::core::WorldPos;
using fudo::sim::SetAmbientWindCommand;
using fudo::sim::WaterDesc;
using fudo::sim::WindDesc;
using fudo::sim::WindVelocity;
using fudo::terrain::FillBoxCommand;
using fudo::terrain::SetMaterialCommand;
using fudo::terrain::TerrainDesc;
using fudo::tests::EarthGravity;
using fudo::world::WaterAreaDesc;
using fudo::world::WindAreaDesc;
using fudo::world::World;
using fudo::world::WorldDesc;

namespace
{
constexpr int32_t X = 0;
constexpr int32_t Y = 1;
constexpr int32_t Z = 2;

constexpr MaterialId Stone = 1;
constexpr MaterialId Leaves = 2; // Not solid

constexpr MaterialDef Materials[] = {
    { Stone, "Stone", true },
    { Leaves, "Leaves", false },
};

constexpr double StepSeconds = 1.0 / 30.0;

/** Terrain cells of 0.5 m. */
constexpr TerrainDesc TerrainSettings{ GridSpace{ 0.5, 2 }, 64 };

/** Wind cells of 1 m, so each holds 2 x 2 x 2 terrain cells. */
constexpr WindDesc WindSettings{ GridSpace{ 1.0, 2 }, StepSeconds, 50, WindVelocity{} };

// 3 x 3 x 3 chunks of 4 x 4 x 4 wind cells
constexpr WindAreaDesc Area{ ChunkCoord{ -1, -1, -1 }, ChunkCoord{ 1, 1, 1 } };
constexpr int32_t FirstWindCell = -4;
constexpr int32_t LastWindCell = 7;

WorldDesc MakeDesc(const TerrainDesc* terrain, const WindDesc* wind, const WindAreaDesc& area = Area)
{
    WorldDesc desc;
    desc.EmptyMaterial = MaterialDef{ EmptyMaterialId, "Air", false };
    desc.Materials = Materials;
    desc.Terrain = terrain;
    desc.StepSeconds = StepSeconds;
    desc.Wind = wind;
    desc.WindArea = area;
    return desc;
}

World MakeWorld(const WorldDesc& desc)
{
    fudo::core::Result<World> world = World::Create(desc);
    REQUIRE(world.HasValue());
    return std::move(*world);
}

void Fill(World& world, const CellBox& terrainCells, MaterialId material)
{
    REQUIRE(world.Enqueue(FillBoxCommand{ terrainCells, material }).IsSuccess());
}

float GetSolidShare(const World& world, const CellCoord& windCell)
{
    const float* share = world.GetWind()->TryGetSolidShare(windCell);
    REQUIRE(share != nullptr);
    return *share;
}

/** How open the face of a wind cell toward + along an axis is. */
float GetNextOpenShare(const World& world, const CellCoord& windCell, int32_t axis)
{
    const float* share = world.GetWind()->TryGetNextOpenShare(windCell, axis);
    REQUIRE(share != nullptr);
    return *share;
}

/** The terrain cells in a wind cell of the test settings. */
CellBox GetTerrainCells(const CellCoord& windCell)
{
    return fudo::core::GetCellsInCell(WindSettings.Space, windCell, TerrainSettings.Space);
}

/** The wind at the center of a wind cell. */
WindVelocity FindVelocity(const World& world, const CellCoord& windCell)
{
    const double cellSize = world.GetWind()->GetSpace().CellSize;
    return world.GetWind()->FindVelocity(WorldPos{ (windCell.X + 0.5) * cellSize, (windCell.Y + 0.5) * cellSize, (windCell.Z + 0.5) * cellSize });
}
} // namespace

TEST_CASE("A world has wind only if its desc asks for it", "[world][wind]")
{
    SECTION("Without wind")
    {
        World world = MakeWorld(MakeDesc(&TerrainSettings, nullptr));
        CHECK(world.GetWind() == nullptr);

        const fudo::core::ValidationResult result = world.Enqueue(SetAmbientWindCommand{ WindVelocity{ 1.0f, 0.0f, 0.0f } });
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
        world.Step();
    }
    SECTION("With wind and no terrain, every chunk of the area exists and is open")
    {
        World world = MakeWorld(MakeDesc(nullptr, &WindSettings));
        constexpr int32_t ChunksAlongAxis = 3;
        CHECK(world.GetWind()->GetChunkCount() == ChunksAlongAxis * ChunksAlongAxis * ChunksAlongAxis);
        CHECK(GetSolidShare(world, CellCoord{ FirstWindCell, FirstWindCell, FirstWindCell }) == 0.0f);
        CHECK(GetSolidShare(world, CellCoord{ LastWindCell, LastWindCell, LastWindCell }) == 0.0f);
        CHECK(world.GetWind()->TryGetSolidShare(CellCoord{ LastWindCell + 1, 0, 0 }) == nullptr);

        // A new ambient wind is applied at the next Step
        const WindVelocity ambient{ 2.0f, -1.0f, 0.0f };
        REQUIRE(world.Enqueue(SetAmbientWindCommand{ ambient }).IsSuccess());
        CHECK(world.GetWind()->GetAmbientWind() == WindVelocity{});
        world.Step();
        CHECK(world.GetWind()->GetAmbientWind() == ambient);
    }
}

TEST_CASE("Create fails for invalid wind", "[world][wind]")
{
    const TerrainDesc* terrain = &TerrainSettings;
    WindDesc wind = WindSettings;
    WindAreaDesc area = Area;
    const int32_t lastChunk = std::numeric_limits<int32_t>::max() >> WindSettings.Space.ChunkShift;

    SECTION("A wind desc whose values were never set")
    {
        wind = WindDesc{};
    }
    SECTION("An area that was never set")
    {
        area = WindAreaDesc{};
    }
    SECTION("An area that is empty only along Z")
    {
        area.MaxChunk.Z = area.MinChunk.Z - 1;
    }
    SECTION("An area outside the cells of the wind")
    {
        terrain = nullptr;
        area.MinChunk = area.MaxChunk = ChunkCoord{ 0, 0, lastChunk + 1 };
    }
    SECTION("Wind cells smaller than the terrain cells")
    {
        wind.Space.CellSize = TerrainSettings.Space.CellSize / 2.0;
    }
    SECTION("An area whose terrain cells are outside the range of cell coordinates")
    {
        // The wind cells exist, but the wind cells are twice the terrain cells, so the terrain cells under them do not
        area.MinChunk = area.MaxChunk = ChunkCoord{ lastChunk, 0, 0 };
    }
    SECTION("An area with no wind cells beyond it, whose faces toward + could be seen through")
    {
        wind.Space.CellSize = TerrainSettings.Space.CellSize;
        area.MinChunk = area.MaxChunk = ChunkCoord{ 0, lastChunk, 0 };
    }

    const fudo::core::Result<World> world = World::Create(MakeDesc(terrain, &wind, area));
    REQUIRE(world.HasError());
    CHECK(world.GetError().Code == ErrorCode::InvalidArgument);
}

TEST_CASE("The water advances by the step of the world, and the wind by a whole number of them", "[world][wind]")
{
    WaterDesc water{ ColumnSpace{ 0.5, 2 }, StepSeconds, 1.0, 0.5 };
    WindDesc wind = WindSettings;
    WorldDesc desc = MakeDesc(&TerrainSettings, &wind);
    desc.Water = &water;
    desc.WaterArea = WaterAreaDesc{ ColumnChunkCoord{ 0, 0 }, ColumnChunkCoord{ 0, 0 }, 0.0f };
    desc.Gravity = EarthGravity;
    CHECK(World::Create(desc).HasValue());
    // 0.5 s with steps of 1/30 s, which is not exactly 15 in double
    wind.StepSeconds = 0.5;
    CHECK(World::Create(desc).HasValue());

    SECTION("The water with another step")
    {
        water.StepSeconds = StepSeconds / 2.0;
    }
    SECTION("The wind with a step that is not a whole number of steps of the world")
    {
        wind.StepSeconds = StepSeconds * 1.5;
    }
    SECTION("The wind with a step shorter than the world's")
    {
        wind.StepSeconds = StepSeconds / 2.0;
    }
    SECTION("No step for the world")
    {
        desc.StepSeconds = 0.0;
    }
    const fudo::core::Result<World> world = World::Create(desc);
    REQUIRE(world.HasError());
    CHECK(world.GetError().Code == ErrorCode::InvalidArgument);
}

TEST_CASE("The wind advances at the first Step of the world and then once every few Steps", "[world][wind]")
{
    constexpr int32_t WindStepInterval = 3;
    WindDesc wind = WindSettings;
    wind.StepSeconds = StepSeconds * WindStepInterval;
    World world = MakeWorld(MakeDesc(nullptr, &wind));

    // A new ambient wind is applied when the wind advances
    const WindVelocity first{ 1.0f, 0.0f, 0.0f };
    REQUIRE(world.Enqueue(SetAmbientWindCommand{ first }).IsSuccess());
    world.Step();
    CHECK(world.GetWind()->GetAmbientWind() == first);

    const WindVelocity second{ 2.0f, 0.0f, 0.0f };
    REQUIRE(world.Enqueue(SetAmbientWindCommand{ second }).IsSuccess());
    for (int32_t i = 1; i < WindStepInterval; ++i)
    {
        world.Step();
        CHECK(world.GetWind()->GetAmbientWind() == first);
    }
    world.Step();
    CHECK(world.GetWind()->GetAmbientWind() == second);
}

TEST_CASE("The solid share of a wind cell is how much of it solid terrain fills", "[world][wind]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WindSettings));
    const CellCoord full{ 0, 0, 0 };
    const CellCoord half{ 1, 0, 0 };
    const CellCoord notSolid{ 2, 0, 0 };
    const CellCoord dug{ 3, 0, 0 };

    Fill(world, GetTerrainCells(full), Stone);
    // The lower layer of terrain cells
    CellBox lower = GetTerrainCells(half);
    lower.Max.Z = lower.Min.Z;
    Fill(world, lower, Stone);
    Fill(world, GetTerrainCells(notSolid), Leaves);
    Fill(world, GetTerrainCells(dug), Stone);
    world.Step();
    CHECK(GetSolidShare(world, full) == 1.0f);
    CHECK(GetSolidShare(world, half) == 0.5f);
    CHECK(GetSolidShare(world, notSolid) == 0.0f);
    CHECK(GetSolidShare(world, dug) == 1.0f);
    CHECK(GetSolidShare(world, CellCoord{ 0, 1, 0 }) == 0.0f);

    // Digging opens it again at the next Step
    Fill(world, GetTerrainCells(dug), EmptyMaterialId);
    CHECK(GetSolidShare(world, dug) == 1.0f);
    world.Step();
    CHECK(GetSolidShare(world, dug) == 0.0f);
    CHECK(GetSolidShare(world, full) == 1.0f);
}

TEST_CASE("A wall thinner than a wind cell closes the faces next to it and stops the wind, until it is dug", "[world][wind]")
{
    WindDesc wind = WindSettings;
    constexpr float AmbientSpeed = 5.0f;
    wind.AmbientWind = WindVelocity{ AmbientSpeed, 0.0f, 0.0f };
    World world = MakeWorld(MakeDesc(&TerrainSettings, &wind));
    // One layer of terrain cells, the one toward +X of the wind cells at X 1, across the whole area along Y,
    // and from the bottom up to the wind cells at Z 1
    const CellBox firstCells = GetTerrainCells(CellCoord{ 1, FirstWindCell, FirstWindCell });
    const CellBox wall{
        CellCoord{ firstCells.Max.X, firstCells.Min.Y, firstCells.Min.Z },
        GetTerrainCells(CellCoord{ 1, LastWindCell, 1 }).Max,
    };
    Fill(world, wall, Stone);
    world.Step();

    const CellCoord inWall{ 1, 1, -2 };
    CHECK(GetSolidShare(world, inWall) == 0.5f);
    CHECK(GetNextOpenShare(world, inWall, X) == 0.0f);
    // The face before it is seen through the half of each cell next to it, which the wall is not in
    CHECK(GetNextOpenShare(world, CellCoord{ 0, 1, -2 }, X) == 1.0f);
    // Along the wall, the faces are half closed
    CHECK(GetNextOpenShare(world, inWall, Y) == 0.5f);

    // Almost no wind behind it, after the wind has gone around it
    const CellCoord behind{ 2, 1, -2 };
    constexpr int32_t StepCount = 45;
    for (int32_t step = 0; step < StepCount; ++step)
    {
        world.Step();
    }
    CHECK(FindVelocity(world, behind).X < AmbientSpeed * 0.1f);

    // Digging opens the faces at the next Step
    Fill(world, wall, EmptyMaterialId);
    world.Step();
    CHECK(GetNextOpenShare(world, inWall, X) == 1.0f);
    CHECK(GetSolidShare(world, inWall) == 0.0f);
}

TEST_CASE("A wind cell filled halfway from below leaves its top face open and half closes its sides", "[world][wind]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WindSettings));
    const CellCoord windCell{ 0, 0, 0 };
    // The lower layer of terrain cells
    CellBox lower = GetTerrainCells(windCell);
    lower.Max.Z = lower.Min.Z;
    Fill(world, lower, Stone);
    world.Step();

    CHECK(GetSolidShare(world, windCell) == 0.5f);
    CHECK(GetNextOpenShare(world, windCell, Z) == 1.0f);
    CHECK(GetNextOpenShare(world, windCell, X) == 0.5f);
    CHECK(GetNextOpenShare(world, windCell, Y) == 0.5f);
    // The faces toward it of the cells before it too
    CHECK(GetNextOpenShare(world, CellCoord{ -1, 0, 0 }, X) == 0.5f);
    CHECK(GetNextOpenShare(world, CellCoord{ 0, 0, -1 }, Z) == 0.0f);
}

TEST_CASE("Terrain outside the area of the wind changes nothing", "[world][wind]")
{
    World world = MakeWorld(MakeDesc(&TerrainSettings, &WindSettings));
    // Right beyond the last wind cell, and far away
    const CellBox beyond = GetTerrainCells(CellCoord{ LastWindCell + 1, 0, 0 });
    Fill(world, beyond, Stone);
    Fill(world, CellBox{ CellCoord{ 1000, 1000, 1000 }, CellCoord{ 1001, 1001, 1001 } }, Stone);
    world.Step();
    CHECK(GetSolidShare(world, CellCoord{ LastWindCell, 0, 0 }) == 0.0f);
}

TEST_CASE("The terrain blocks the wind, and digging lets it through again", "[world][wind]")
{
    WindDesc wind = WindSettings;
    constexpr float AmbientSpeed = 5.0f;
    wind.AmbientWind = WindVelocity{ AmbientSpeed, 0.0f, 0.0f };
    World world = MakeWorld(MakeDesc(&TerrainSettings, &wind));
    const CellCoord rock{ 1, 1, 1 };
    Fill(world, GetTerrainCells(rock), Stone);
    world.Step();
    CHECK(FindVelocity(world, rock) == WindVelocity{});

    Fill(world, GetTerrainCells(rock), EmptyMaterialId);
    constexpr int32_t StepCount = 30;
    for (int32_t step = 0; step < StepCount; ++step)
    {
        world.Step();
    }
    CHECK(FindVelocity(world, rock).X > AmbientSpeed / 2.0f);
}

TEST_CASE("A world that starts with a stored terrain has the same solid shares", "[world][wind]")
{
    WorldDesc desc = MakeDesc(&TerrainSettings, &WindSettings);
    World original = MakeWorld(desc);
    Fill(original, CellBox{ CellCoord{ -8, -8, -8 }, CellCoord{ 15, 3, -3 } }, Stone);
    original.Step();
    std::vector<std::byte> data(fudo::terrain::GetSerializedSize(*original.GetTerrain()));
    fudo::terrain::Serialize(*original.GetTerrain(), data);

    desc.TerrainData = data;
    World world = MakeWorld(desc);
    world.Step();
    for (int32_t z = FirstWindCell; z <= LastWindCell; ++z)
    {
        const CellCoord windCell{ 0, 0, z };
        CAPTURE(windCell);
        CHECK(GetSolidShare(world, windCell) == GetSolidShare(original, windCell));
    }
}

TEST_CASE("The solid shares and the open faces match the terrain for any sizes of the cells and chunks", "[world][wind]")
{
    const int32_t terrainChunkShift = GENERATE(0, 2);
    const double windCellSize = GENERATE(0.5, 1.0, 4.0);
    const int32_t windChunkShift = GENERATE(1, 2);
    const TerrainDesc terrain{ GridSpace{ 0.5, terrainChunkShift }, 4 };
    WindDesc wind = WindSettings;
    wind.Space = GridSpace{ windCellSize, windChunkShift };
    const WindAreaDesc area{ ChunkCoord{ -1, -1, -1 }, ChunkCoord{ 0, 0, 0 } };
    CAPTURE(terrainChunkShift, windCellSize, windChunkShift);
    World world = MakeWorld(MakeDesc(&terrain, &wind, area));

    // Boxes over several wind cells, partly filled cells, and more changed chunks than the terrain tracks
    Fill(world, CellBox{ CellCoord{ -9, -3, -5 }, CellCoord{ 2, 0, -1 } }, Stone);
    REQUIRE(world.Enqueue(SetMaterialCommand{ CellCoord{ -1, -1, -1 }, Stone, 100 }).IsSuccess());
    REQUIRE(world.Enqueue(SetMaterialCommand{ CellCoord{ -6, -2, -9 }, Stone, 7 }).IsSuccess());
    world.Step();
    // Then a few edits, fewer than the terrain tracks
    Fill(world, CellBox{ CellCoord{ -4, -3, -4 }, CellCoord{ -4, -3, -3 } }, EmptyMaterialId);
    world.Step();

    const fudo::sim::Wind& windModule = *world.GetWind();
    const fudo::core::MaterialRegistry& materials = world.GetMaterials();
    const CellCoord first = fudo::core::ChunkToCell(wind.Space, area.MinChunk);
    const int32_t lastLocal = fudo::core::GetChunkSizeInCells(wind.Space) - 1;
    const CellCoord last = fudo::core::ChunkToCell(wind.Space, area.MaxChunk) + CellCoord{ lastLocal, lastLocal, lastLocal };
    for (int32_t z = first.Z; z <= last.Z; ++z)
    {
        for (int32_t y = first.Y; y <= last.Y; ++y)
        {
            for (int32_t x = first.X; x <= last.X; ++x)
            {
                const CellCoord windCell{ x, y, z };
                const CellBox terrainCells = fudo::core::GetCellsInCell(wind.Space, windCell, terrain.Space);
                const float expected = static_cast<float>(world.GetTerrain()->GetSolidShare(terrainCells, materials));
                CAPTURE(windCell);
                CHECK(*windModule.TryGetSolidShare(windCell) == expected);
                for (int32_t axis = 0; axis < CellCoord::AxisCount; ++axis)
                {
                    // Seen through the half of the wind cell next to the face and the half of the next one, or both when they are one terrain cell
                    const int32_t halfSize = std::max((terrainCells.Max[axis] - terrainCells.Min[axis] + 1) / 2, 1);
                    CellBox faceCells = terrainCells;
                    faceCells.Min[axis] = terrainCells.Max[axis] + 1 - halfSize;
                    faceCells.Max[axis] = terrainCells.Max[axis] + halfSize;
                    const float expectedOpen = static_cast<float>(1.0 - world.GetTerrain()->GetBlockedShare(faceCells, axis, materials));
                    CAPTURE(axis);
                    CHECK(*windModule.TryGetNextOpenShare(windCell, axis) == expectedOpen);
                }
            }
        }
    }
}
