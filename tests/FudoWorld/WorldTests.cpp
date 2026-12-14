// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <iterator>
#include <string>
#include <utility>

#include "Support/CoreStringMakers.h"
#include "fudo/core/CellBox.h"
#include "fudo/core/Coord.h"
#include "fudo/core/GridSpace.h"
#include "fudo/core/Material.h"
#include "fudo/core/Result.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::EmptyMaterialId;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::MaterialDef;
using fudo::core::MaterialId;
using fudo::terrain::FillBoxCommand;
using fudo::terrain::SetMaterialCommand;
using fudo::terrain::Terrain;
using fudo::terrain::TerrainDesc;
using fudo::world::World;
using fudo::world::WorldDesc;

namespace
{
constexpr MaterialId Stone = 1;
constexpr MaterialId Sand = 2;
constexpr MaterialId Unregistered = 99;

constexpr MaterialDef Air{ EmptyMaterialId, "Air", false };
constexpr MaterialDef Materials[] = {
    { Stone, "Stone", true },
    { Sand, "Sand", true },
};
constexpr int32_t MaterialCount = static_cast<int32_t>(std::size(Materials));

constexpr TerrainDesc ValidTerrain{ GridSpace{ 0.5, 2 }, 16 };

WorldDesc MakeDesc(const TerrainDesc* terrain)
{
    WorldDesc desc;
    desc.EmptyMaterial = Air;
    desc.Materials = Materials;
    desc.MaterialCount = MaterialCount;
    desc.Terrain = terrain;
    return desc;
}

World MakeWorld(const TerrainDesc* terrain)
{
    fudo::core::Result<World> world = World::Create(MakeDesc(terrain));
    REQUIRE(world.HasValue());
    return std::move(*world);
}
} // namespace

TEST_CASE("Create registers the materials", "[world]")
{
    const World world = MakeWorld(&ValidTerrain);
    const fudo::core::MaterialRegistry& materials = world.GetMaterials();
    CHECK(materials.IsRegistered(EmptyMaterialId));
    CHECK(materials.IsRegistered(Stone));
    CHECK(materials.IsRegistered(Sand));
    CHECK_FALSE(materials.IsRegistered(Unregistered));
    CHECK(std::string(materials.Get(Stone).Name) == "Stone");
    CHECK(std::string(materials.Get(EmptyMaterialId).Name) == "Air");
}

TEST_CASE("A world is created with only the modules its desc asks for", "[world]")
{
    SECTION("With terrain")
    {
        const World world = MakeWorld(&ValidTerrain);
        REQUIRE(world.GetTerrain() != nullptr);
        CHECK(world.GetTerrain()->GetSpace().CellSize == ValidTerrain.Space.CellSize);
    }

    SECTION("Without terrain")
    {
        const World world = MakeWorld(nullptr);
        CHECK(world.GetTerrain() == nullptr);
    }
}

TEST_CASE("Create fails for an invalid desc", "[world]")
{
    WorldDesc desc = MakeDesc(&ValidTerrain);

    SECTION("A negative MaterialCount")
    {
        desc.MaterialCount = -1;
    }

    SECTION("A null Materials with a positive MaterialCount")
    {
        desc.Materials = nullptr;
    }

    SECTION("An empty material whose Id is not EmptyMaterialId")
    {
        desc.EmptyMaterial = MaterialDef{ Stone, "Stone", true };
    }

    SECTION("A default empty material, whose values were never set (no Name)")
    {
        desc.EmptyMaterial = MaterialDef{};
    }

    SECTION("An invalid terrain")
    {
        const TerrainDesc invalidTerrain{ GridSpace{}, 16 };
        desc.Terrain = &invalidTerrain;
        const fudo::core::Result<World> world = World::Create(desc);
        REQUIRE(world.HasError());
        CHECK(world.GetError().Code == ErrorCode::InvalidArgument);
        return;
    }

    const fudo::core::Result<World> world = World::Create(desc);
    REQUIRE(world.HasError());
    CHECK(world.GetError().Code == ErrorCode::InvalidArgument);
}

TEST_CASE("Create fails for a material that is registered twice", "[world]")
{
    const MaterialDef duplicated[] = {
        { Stone, "Stone", true },
        { Stone, "Another stone", true },
    };
    WorldDesc desc = MakeDesc(&ValidTerrain);
    desc.Materials = duplicated;
    desc.MaterialCount = static_cast<int32_t>(std::size(duplicated));

    const fudo::core::Result<World> world = World::Create(desc);
    REQUIRE(world.HasError());
    CHECK(world.GetError().Code == ErrorCode::AlreadyExists);
}

TEST_CASE("A world needs no materials other than the empty one", "[world]")
{
    WorldDesc desc = MakeDesc(&ValidTerrain);
    desc.Materials = nullptr;
    desc.MaterialCount = 0;
    CHECK(World::Create(desc).HasValue());
}

TEST_CASE("A terrain edit is applied at the next Step", "[world]")
{
    World world = MakeWorld(&ValidTerrain);
    const CellCoord cell{ 1, 2, 3 };

    CHECK(world.EnqueueTerrainEdit(SetMaterialCommand{ cell, Stone }).IsSuccess());
    CHECK(world.GetTerrain()->GetMaterial(cell) == EmptyMaterialId);

    world.Step();
    CHECK(world.GetTerrain()->GetMaterial(cell) == Stone);

    // Digging is setting the empty material, which is always registered
    CHECK(world.EnqueueTerrainEdit(SetMaterialCommand{ cell, EmptyMaterialId }).IsSuccess());
    world.Step();
    CHECK(world.GetTerrain()->GetMaterial(cell) == EmptyMaterialId);
}

TEST_CASE("A terrain edit with an unregistered material is rejected and not queued", "[world]")
{
    World world = MakeWorld(&ValidTerrain);
    const CellCoord cell{ 1, 2, 3 };

    const fudo::core::ValidationResult result = world.EnqueueTerrainEdit(SetMaterialCommand{ cell, Unregistered });
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::InvalidArgument);

    world.Step();
    CHECK(world.GetTerrain()->GetMaterial(cell) == EmptyMaterialId);
    CHECK(world.GetTerrain()->GetRevision() == 0);
}

TEST_CASE("A terrain edit fails in a world without terrain", "[world]")
{
    World world = MakeWorld(nullptr);
    const fudo::core::ValidationResult result = world.EnqueueTerrainEdit(SetMaterialCommand{ CellCoord{ 0, 0, 0 }, Stone });
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::InvalidArgument);

    world.Step(); // Nothing to step, and nothing breaks
}

TEST_CASE("The terrain keeps its address when the world is moved to a world without terrain", "[world]")
{
    World world = MakeWorld(&ValidTerrain);
    const Terrain* terrain = world.GetTerrain();

    World moved(std::move(world));
    CHECK(moved.GetTerrain() == terrain);

    World assigned = MakeWorld(nullptr);
    assigned = std::move(moved);
    CHECK(assigned.GetTerrain() == terrain);

    // The pointer taken before the moves still reads the terrain
    const CellCoord cell{ 1, 2, 3 };
    CHECK(assigned.EnqueueTerrainEdit(SetMaterialCommand{ cell, Sand }).IsSuccess());
    assigned.Step();
    CHECK(terrain->GetMaterial(cell) == Sand);
}

TEST_CASE("Move assignment passes the source's terrain to a destination that had its own terrain", "[world]")
{
    World destination = MakeWorld(&ValidTerrain);
    World source = MakeWorld(&ValidTerrain);
    const Terrain* destinationTerrain = destination.GetTerrain();
    const Terrain* sourceTerrain = source.GetTerrain();
    REQUIRE(destinationTerrain != sourceTerrain);

    // The destination releases its own terrain (destinationTerrain must not be used after this)
    // and owns the source's terrain from now on
    destination = std::move(source);
    CHECK(destination.GetTerrain() == sourceTerrain);

    // The pointer to the source's terrain is still valid, and now depends on the destination
    const CellCoord cell{ 1, 2, 3 };
    CHECK(destination.EnqueueTerrainEdit(SetMaterialCommand{ cell, Stone }).IsSuccess());
    destination.Step();
    CHECK(sourceTerrain->GetMaterial(cell) == Stone);
}

TEST_CASE("A box fill is applied at the next Step", "[world]")
{
    World world = MakeWorld(&ValidTerrain);
    const CellBox box{ CellCoord{ 0, 0, 0 }, CellCoord{ 1, 1, 1 } };

    CHECK(world.EnqueueTerrainEdit(FillBoxCommand{ box, Stone }).IsSuccess());
    CHECK(world.GetTerrain()->GetMaterial(box.Max) == EmptyMaterialId);

    world.Step();
    CHECK(world.GetTerrain()->GetMaterial(box.Min) == Stone);
    CHECK(world.GetTerrain()->GetMaterial(box.Max) == Stone);
}

TEST_CASE("A box fill with an unregistered material or an empty box is rejected and not queued", "[world]")
{
    World world = MakeWorld(&ValidTerrain);
    const CellBox box{ CellCoord{ 0, 0, 0 }, CellCoord{ 1, 1, 1 } };

    SECTION("An unregistered material")
    {
        const fudo::core::ValidationResult result = world.EnqueueTerrainEdit(FillBoxCommand{ box, Unregistered });
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    }
    SECTION("Min above Max on an axis")
    {
        const CellBox empty{ CellCoord{ 0, 0, 2 }, CellCoord{ 1, 1, 1 } };
        const fudo::core::ValidationResult result = world.EnqueueTerrainEdit(FillBoxCommand{ empty, Stone });
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    }

    world.Step();
    CHECK(world.GetTerrain()->GetChunkCount() == 0);
}
