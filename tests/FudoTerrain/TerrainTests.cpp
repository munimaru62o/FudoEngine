// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "fudo/core/ChangeTracker.h"
#include "fudo/core/Coord.h"
#include "fudo/core/GridSpace.h"
#include "fudo/core/Material.h"
#include "fudo/core/Result.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Terrain.h"

using fudo::core::CellCoord;
using fudo::core::ChangeReadResult;
using fudo::core::ChunkChangeKind;
using fudo::core::ChunkCoord;
using fudo::core::EmptyMaterialId;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::MaterialId;
using fudo::terrain::SetMaterialCommand;
using fudo::terrain::Terrain;
using fudo::terrain::TerrainChunkChange;
using fudo::terrain::TerrainDesc;

namespace
{
    constexpr GridSpace TerrainSpace{ 0.5, 2 };   // 4 cells per chunk side
    constexpr int32_t   MaxTrackedChunks = 16;
    constexpr TerrainDesc ValidDesc{ TerrainSpace, MaxTrackedChunks };

    constexpr MaterialId Stone = 1;
    constexpr MaterialId Sand = 2;

    Terrain MakeTerrain()
    {
        fudo::core::Result<Terrain> terrain = Terrain::Create(ValidDesc);
        REQUIRE(terrain.HasValue());
        return std::move(*terrain);
    }

    void SetAndApply(Terrain& terrain, const CellCoord& cell, MaterialId material)
    {
        terrain.Enqueue(SetMaterialCommand{ cell, material });
        terrain.ApplyCommands();
    }

    // A reader that keeps the revision it last saw, like the display would
    struct Reader
    {
        uint64_t LastSeen = 0;
        bool NeededFullRebuild = false;
        std::vector<TerrainChunkChange> Changes;

        void Read(const Terrain& terrain)
        {
            Changes.clear();
            const ChangeReadResult result =
                terrain.ForEachChangedChunk(LastSeen, [this](const TerrainChunkChange& change) { Changes.push_back(change); });
            LastSeen = result.Revision;
            NeededFullRebuild = result.NeedsFullRebuild;
        }

        std::vector<ChunkCoord> Coords() const
        {
            std::vector<ChunkCoord> coords;
            for (const TerrainChunkChange& change : Changes)
            {
                coords.push_back(change.Coord);
            }
            return coords;
        }
    };
}

TEST_CASE("Validate accepts a valid TerrainDesc and rejects invalid ones", "[terrain]")
{
    CHECK(Validate(ValidDesc).IsSuccess());

    SECTION("An invalid GridSpace")
    {
        const TerrainDesc desc{ GridSpace{}, MaxTrackedChunks };
        const fudo::core::ValidationResult result = Validate(desc);
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    }

    SECTION("MaxTrackedChunks of 0")
    {
        const TerrainDesc desc{ TerrainSpace, 0 };
        const fudo::core::ValidationResult result = Validate(desc);
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    }

    SECTION("A default TerrainDesc, whose values were never set")
    {
        CHECK(Validate(TerrainDesc{}).HasError());
    }
}

TEST_CASE("Create fails with the error of Validate", "[terrain]")
{
    const fudo::core::Result<Terrain> terrain = Terrain::Create(TerrainDesc{ TerrainSpace, 0 });
    REQUIRE(terrain.HasError());
    CHECK(terrain.GetError().Code == ErrorCode::InvalidArgument);
}

TEST_CASE("A new terrain is empty everywhere and has no chunks", "[terrain]")
{
    const Terrain terrain = MakeTerrain();
    CHECK(terrain.GetSpace().CellSize == TerrainSpace.CellSize);
    CHECK(terrain.GetSpace().ChunkShift == TerrainSpace.ChunkShift);
    CHECK(terrain.GetChunkCount() == 0);
    CHECK(terrain.GetRevision() == 0);
    CHECK(terrain.GetMaterial(CellCoord{ 0, 0, 0 }) == EmptyMaterialId);
    CHECK(terrain.GetMaterial(CellCoord{ -100, 37, 5 }) == EmptyMaterialId);
    CHECK_FALSE(terrain.FindChunkView(ChunkCoord{ 0, 0, 0 }).has_value());
}

TEST_CASE("A queued edit changes nothing until ApplyCommands", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellCoord cell{ 1, 2, 3 };
    terrain.Enqueue(SetMaterialCommand{ cell, Stone });
    CHECK(terrain.GetMaterial(cell) == EmptyMaterialId);
    CHECK(terrain.GetChunkCount() == 0);
    CHECK(terrain.GetRevision() == 0);

    terrain.ApplyCommands();
    CHECK(terrain.GetMaterial(cell) == Stone);
}

TEST_CASE("Placing a material creates its chunk, with the other cells empty", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellCoord cell{ 1, 2, 3 };
    SetAndApply(terrain, cell, Stone);

    CHECK(terrain.GetChunkCount() == 1);
    CHECK(terrain.GetMaterial(cell) == Stone);
    CHECK(terrain.GetMaterial(CellCoord{ 0, 0, 0 }) == EmptyMaterialId);   // Same chunk
    CHECK(terrain.FindChunkView(ChunkCoord{ 0, 0, 0 }).has_value());
}

TEST_CASE("Cells with negative coordinates go to their own chunks", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellCoord negative{ -1, -1, -1 };
    SetAndApply(terrain, negative, Stone);

    CHECK(terrain.GetMaterial(negative) == Stone);
    CHECK(terrain.GetMaterial(CellCoord{ 0, 0, 0 }) == EmptyMaterialId);
    CHECK(terrain.FindChunkView(ChunkCoord{ -1, -1, -1 }).has_value());
    CHECK_FALSE(terrain.FindChunkView(ChunkCoord{ 0, 0, 0 }).has_value());
}

TEST_CASE("Digging where no chunk exists creates no chunk and records no change", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    SetAndApply(terrain, CellCoord{ 1, 2, 3 }, EmptyMaterialId);
    CHECK(terrain.GetChunkCount() == 0);
    CHECK(terrain.GetRevision() == 0);
}

TEST_CASE("Digging a placed cell makes it empty again and keeps the chunk", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellCoord cell{ 1, 2, 3 };
    SetAndApply(terrain, cell, Stone);
    SetAndApply(terrain, cell, EmptyMaterialId);

    CHECK(terrain.GetMaterial(cell) == EmptyMaterialId);
    CHECK(terrain.GetChunkCount() == 1);
}

TEST_CASE("Edits are applied in the order they were queued", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellCoord cell{ 1, 2, 3 };
    terrain.Enqueue(SetMaterialCommand{ cell, Stone });
    terrain.Enqueue(SetMaterialCommand{ cell, Sand });
    terrain.ApplyCommands();
    CHECK(terrain.GetMaterial(cell) == Sand);

    // Each ApplyCommands applies only what was queued before it
    terrain.ApplyCommands();
    CHECK(terrain.GetMaterial(cell) == Sand);
}

TEST_CASE("A reader gets each changed chunk once per ApplyCommands, in the order of their first change", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    Reader reader;

    const int32_t chunkSize = fudo::core::GetChunkSizeInCells(TerrainSpace);
    const ChunkCoord first{ 1, 0, 0 };
    const ChunkCoord second{ 0, 0, 0 };
    const CellCoord firstOrigin = fudo::core::ChunkToCell(TerrainSpace, first);

    // Fill a whole row of the first chunk, then one cell of the second, then the first chunk again
    for (int32_t x = 0; x < chunkSize; ++x)
    {
        terrain.Enqueue(SetMaterialCommand{ CellCoord{ firstOrigin.X + x, firstOrigin.Y, firstOrigin.Z }, Stone });
    }
    terrain.Enqueue(SetMaterialCommand{ CellCoord{ 0, 0, 0 }, Sand });
    terrain.Enqueue(SetMaterialCommand{ firstOrigin, Sand });
    terrain.ApplyCommands();

    reader.Read(terrain);
    CHECK_FALSE(reader.NeededFullRebuild);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ first, second });
    CHECK(terrain.GetRevision() == 2);   // One record per changed chunk, not per changed cell

    // The next read gets only the chunks changed after the previous one
    SetAndApply(terrain, CellCoord{ 0, 0, 1 }, Stone);
    reader.Read(terrain);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ second });
}

TEST_CASE("A change gives a view of the chunk's current cells", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellCoord cell{ 1, 2, 3 };
    SetAndApply(terrain, cell, Stone);

    Reader reader;
    reader.Read(terrain);
    REQUIRE(reader.Changes.size() == 1);
    const TerrainChunkChange& change = reader.Changes[0];
    CHECK(change.Kind == ChunkChangeKind::Changed);
    REQUIRE(change.View.has_value());
    CHECK(change.View->GetCoord() == ChunkCoord{ 0, 0, 0 });

    // Every cell of the view matches GetMaterial
    const CellCoord origin = fudo::core::ChunkToCell(TerrainSpace, change.Coord);
    for (int32_t index = 0; index < change.View->GetCellCount(); ++index)
    {
        const CellCoord local = fudo::core::IndexToLocal(TerrainSpace, index);
        const CellCoord world{ origin.X + local.X, origin.Y + local.Y, origin.Z + local.Z };
        CHECK(change.View->Get(local) == terrain.GetMaterial(world));
    }
    CHECK(change.View->Get(fudo::core::CellToLocal(TerrainSpace, cell)) == Stone);
}

TEST_CASE("Setting a cell to the material it already has records no change", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellCoord cell{ 1, 2, 3 };
    SetAndApply(terrain, cell, Stone);
    const uint64_t revision = terrain.GetRevision();

    SetAndApply(terrain, cell, Stone);
    CHECK(terrain.GetRevision() == revision);
}

TEST_CASE("A reader that misses too many changed chunks is told to rebuild everything", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    Reader reader;

    // Change more chunks than are tracked, enough to make the tracker discard some of them
    const int32_t chunkSize = fudo::core::GetChunkSizeInCells(TerrainSpace);
    const int32_t changedChunks = MaxTrackedChunks * fudo::core::ChangeTracker::CompactThresholdFactor + 1;
    for (int32_t i = 0; i < changedChunks; ++i)
    {
        SetAndApply(terrain, CellCoord{ i * chunkSize, 0, 0 }, Stone);
    }

    reader.Read(terrain);
    CHECK(reader.NeededFullRebuild);
    CHECK(reader.Changes.empty());

    // Rebuilding visits every chunk with GetChunkView
    CHECK(terrain.GetChunkCount() == changedChunks);
    for (int32_t i = 0; i < terrain.GetChunkCount(); ++i)
    {
        CHECK(terrain.GetChunkView(i).Get(CellCoord{ 0, 0, 0 }) == Stone);
    }
}

TEST_CASE("Edits queued while reading changes wait for the next ApplyCommands", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    SetAndApply(terrain, CellCoord{ 0, 0, 0 }, Stone);

    // Like a coupling rule that reacts to a terrain change with another edit
    const CellCoord above{ 0, 0, 1 };
    const ChangeReadResult result = terrain.ForEachChangedChunk(0, [&](const TerrainChunkChange&)
    {
        terrain.Enqueue(SetMaterialCommand{ above, Sand });
    });
    CHECK_FALSE(result.NeedsFullRebuild);
    CHECK(terrain.GetMaterial(above) == EmptyMaterialId);

    terrain.ApplyCommands();
    CHECK(terrain.GetMaterial(above) == Sand);
}
