// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#include "Fakes/AssertSpy.h"
#include "Support/CellBoxes.h"
#include "Support/CoreStringMakers.h"
#include "Support/TerrainStringMakers.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/geometry/ShapeCells.h"
#include "fudo/core/grid/ChangeTracker.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/terrain/TerrainCell.h"

using Catch::Approx;
using fudo::core::AxisX;
using fudo::core::AxisY;
using fudo::core::AxisZ;
using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ChangeReadResult;
using fudo::core::ChunkChangeKind;
using fudo::core::ChunkCoord;
using fudo::core::ColumnBox;
using fudo::core::ColumnCoord;
using fudo::core::EmptyMaterialId;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::MaterialDef;
using fudo::core::MaterialId;
using fudo::core::MaterialRegistry;
using fudo::core::WorldPos;
using fudo::terrain::EditCommand;
using fudo::terrain::FillBoxCommand;
using fudo::terrain::FullFill;
using fudo::terrain::GetFillRatio;
using fudo::terrain::MakeFill;
using fudo::terrain::SetMaterialCommand;
using fudo::terrain::Terrain;
using fudo::terrain::TerrainCell;
using fudo::terrain::TerrainChunkChange;
using fudo::terrain::TerrainDesc;
using fudo::terrain::TerrainGap;
using fudo::terrain::TerrainGround;
using fudo::terrain::TerrainHit;
using fudo::tests::IsInBox;
using fudo::tests::ScopedAssertSpy;

namespace
{
/** 4 cells per chunk side. */
constexpr GridSpace TerrainSpace{ 0.5, 2 };
constexpr int32_t MaxTrackedChunks = 16;
constexpr TerrainDesc ValidDesc{ TerrainSpace, MaxTrackedChunks };

constexpr MaterialId Stone = 1;
constexpr MaterialId Sand = 2;
constexpr MaterialId Leaves = 3; // Not solid

Terrain MakeTerrain()
{
    fudo::core::Result<Terrain> terrain = Terrain::Create(ValidDesc);
    REQUIRE(terrain.HasValue());
    return std::move(*terrain);
}

MaterialRegistry MakeMaterials()
{
    fudo::core::Result<MaterialRegistry> materials = MaterialRegistry::Create(MaterialDef{ EmptyMaterialId, "Air", false });
    REQUIRE(materials.HasValue());
    REQUIRE(materials->Register(MaterialDef{ Stone, "Stone", true }).IsSuccess());
    REQUIRE(materials->Register(MaterialDef{ Sand, "Sand", true }).IsSuccess());
    REQUIRE(materials->Register(MaterialDef{ Leaves, "Leaves", false }).IsSuccess());
    return std::move(*materials);
}

void Enqueue(Terrain& terrain, const EditCommand& command)
{
    REQUIRE(terrain.Enqueue(command).IsSuccess());
}

void SetAndApply(Terrain& terrain, const CellCoord& cell, MaterialId material)
{
    Enqueue(terrain, SetMaterialCommand{ cell, material });
    terrain.ApplyCommands();
}

void FillAndApply(Terrain& terrain, const CellBox& box, MaterialId material)
{
    Enqueue(terrain, FillBoxCommand{ box, material });
    terrain.ApplyCommands();
}

constexpr double NoCeiling = std::numeric_limits<double>::infinity();

std::vector<TerrainGap> GetGaps(const Terrain& terrain, const ColumnBox& columns)
{
    std::vector<TerrainGap> gaps;
    terrain.ForEachGap(columns, MakeMaterials(), [&gaps](const TerrainGap& gap) { gaps.push_back(gap); });
    return gaps;
}

/** The gap over cell floorZ, filled as much as floorFill, and under cell ceilingZ. */
TerrainGap MakeGap(int32_t floorZ, uint8_t floorFill, int32_t ceilingZ)
{
    return TerrainGap{ (floorZ + GetFillRatio(floorFill)) * TerrainSpace.CellSize, ceilingZ * TerrainSpace.CellSize };
}

/** The gap over cell floorZ, open to the sky. */
TerrainGap MakeOpenGap(int32_t floorZ, uint8_t floorFill)
{
    return TerrainGap{ (floorZ + GetFillRatio(floorFill)) * TerrainSpace.CellSize, NoCeiling };
}

/**
 * @struct Reader
 * @brief A reader that keeps the revision it last saw, like the display would.
 */
struct Reader
{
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

    uint64_t LastSeen = 0;
    bool NeededFullRebuild = false;
    std::vector<TerrainChunkChange> Changes;
};
} // namespace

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
    Enqueue(terrain, SetMaterialCommand{ cell, Stone });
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
    CHECK(terrain.GetMaterial(CellCoord{ 0, 0, 0 }) == EmptyMaterialId); // Same chunk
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
    Enqueue(terrain, SetMaterialCommand{ cell, Stone });
    Enqueue(terrain, SetMaterialCommand{ cell, Sand });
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
        Enqueue(terrain, SetMaterialCommand{ CellCoord{ firstOrigin.X + x, firstOrigin.Y, firstOrigin.Z }, Stone });
    }
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ 0, 0, 0 }, Sand });
    Enqueue(terrain, SetMaterialCommand{ firstOrigin, Sand });
    terrain.ApplyCommands();

    reader.Read(terrain);
    CHECK_FALSE(reader.NeededFullRebuild);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ first, second });
    CHECK(terrain.GetRevision() == 2); // One record per changed chunk, not per changed cell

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

    // Every cell of the view matches GetCell
    const CellCoord origin = fudo::core::ChunkToCell(TerrainSpace, change.Coord);
    for (int32_t index = 0; index < change.View->GetCellCount(); ++index)
    {
        const CellCoord local = fudo::core::IndexToLocal(TerrainSpace, index);
        const CellCoord world{ origin.X + local.X, origin.Y + local.Y, origin.Z + local.Z };
        CHECK(change.View->Get(local) == terrain.GetCell(world));
    }
    CHECK(change.View->Get(fudo::core::CellToLocal(TerrainSpace, cell)) == TerrainCell{ Stone, FullFill });
}

TEST_CASE("Setting a cell to the material and fill it already has records no change", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellCoord cell{ 1, 2, 3 };
    SetAndApply(terrain, cell, Stone);
    const uint64_t revision = terrain.GetRevision();

    SetAndApply(terrain, cell, Stone);
    CHECK(terrain.GetRevision() == revision);

    // Another fill of the same material is a change
    Enqueue(terrain, SetMaterialCommand{ cell, Stone, FullFill / 2 });
    terrain.ApplyCommands();
    CHECK(terrain.GetRevision() > revision);
}

TEST_CASE("A placed material fills the whole cell unless the edit gives a fill", "[terrain]")
{
    constexpr uint8_t PartFill = 100;
    Terrain terrain = MakeTerrain();
    const CellCoord full{ 0, 0, 0 };
    const CellCoord part{ 1, 0, 0 };
    const CellBox box{ CellCoord{ -3, -2, -1 }, CellCoord{ 2, 1, -1 } };
    Enqueue(terrain, SetMaterialCommand{ full, Stone });
    Enqueue(terrain, SetMaterialCommand{ part, Sand, PartFill });
    Enqueue(terrain, FillBoxCommand{ box, Stone, PartFill });
    terrain.ApplyCommands();

    CHECK(terrain.GetCell(full) == TerrainCell{ Stone, FullFill });
    CHECK(terrain.GetCell(part) == TerrainCell{ Sand, PartFill });
    CHECK(terrain.GetMaterial(part) == Sand);
    CHECK(terrain.GetCell(box.Min) == TerrainCell{ Stone, PartFill });
    CHECK(terrain.GetCell(box.Max) == TerrainCell{ Stone, PartFill });
}

TEST_CASE("Edits keep every cell valid: the empty material fills nothing, and a fill of 0 digs", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellCoord cell{ 1, 2, 3 };

    SECTION("The empty material with a fill")
    {
        SetAndApply(terrain, cell, Stone);
        Enqueue(terrain, SetMaterialCommand{ cell, EmptyMaterialId, FullFill });
        terrain.ApplyCommands();
        CHECK(terrain.GetCell(cell) == TerrainCell{});
    }

    SECTION("A material with a fill of 0")
    {
        SetAndApply(terrain, cell, Stone);
        Enqueue(terrain, SetMaterialCommand{ cell, Sand, 0 });
        terrain.ApplyCommands();
        CHECK(terrain.GetCell(cell) == TerrainCell{});
    }

    SECTION("A box with a fill of 0, where no chunk exists")
    {
        Reader reader;
        reader.Read(terrain);
        Enqueue(terrain, FillBoxCommand{ CellBox{ CellCoord{ 0, 0, 0 }, CellCoord{ 9, 9, 9 } }, Stone, 0 });
        terrain.ApplyCommands();
        CHECK(terrain.GetChunkCount() == 0);
        reader.Read(terrain);
        CHECK(reader.Changes.empty());
    }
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
        CHECK(terrain.GetChunkView(i).Get(CellCoord{ 0, 0, 0 }).Material == Stone);
    }
}

TEST_CASE("Edits queued while reading changes wait for the next ApplyCommands", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    SetAndApply(terrain, CellCoord{ 0, 0, 0 }, Stone);

    // Like a coupling rule that reacts to a terrain change with another edit
    const CellCoord above{ 0, 0, 1 };
    const ChangeReadResult result =
        terrain.ForEachChangedChunk(0, [&](const TerrainChunkChange&) { Enqueue(terrain, SetMaterialCommand{ above, Sand }); });
    CHECK_FALSE(result.NeedsFullRebuild);
    CHECK(terrain.GetMaterial(above) == EmptyMaterialId);

    terrain.ApplyCommands();
    CHECK(terrain.GetMaterial(above) == Sand);
}

TEST_CASE("Filling a box sets every cell inside it and none outside", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    // Crosses chunk boundaries on X and Y, including negative coordinates (4 cells per chunk side)
    const CellBox box{ CellCoord{ -2, -1, 0 }, CellCoord{ 5, 2, 1 } };
    FillAndApply(terrain, box, Stone);

    const CellCoord one{ 1, 1, 1 };
    const CellBox boxAndAround{ box.Min - one, box.Max + one };
    ForEachCellInBox(boxAndAround, [&](const CellCoord& cell) {
        CAPTURE(cell);
        CHECK(terrain.GetMaterial(cell) == (IsInBox(box, cell) ? Stone : EmptyMaterialId));
    });
    // Chunks -1 to 1 on X, -1 to 0 on Y, 0 on Z
    CHECK(terrain.GetChunkCount() == 3 * 2 * 1);
}

TEST_CASE("Filling a box with the empty material digs it and creates no chunk", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellBox box{ CellCoord{ -5, -5, -5 }, CellCoord{ 5, 5, 5 } };

    FillAndApply(terrain, box, EmptyMaterialId);
    CHECK(terrain.GetChunkCount() == 0);
    CHECK(terrain.GetRevision() == 0);

    // Digging part of a filled box empties only that part and keeps the chunks
    FillAndApply(terrain, box, Stone);
    const int32_t chunkCount = terrain.GetChunkCount();
    const CellBox dug{ CellCoord{ 0, 0, 0 }, CellCoord{ 5, 5, 5 } };
    FillAndApply(terrain, dug, EmptyMaterialId);
    CHECK(terrain.GetMaterial(CellCoord{ 0, 0, 0 }) == EmptyMaterialId);
    CHECK(terrain.GetMaterial(CellCoord{ 5, 5, 5 }) == EmptyMaterialId);
    CHECK(terrain.GetMaterial(CellCoord{ -1, 0, 0 }) == Stone);
    CHECK(terrain.GetChunkCount() == chunkCount);
}

TEST_CASE("Filling a box records only the chunks whose cells changed, once each", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    Reader reader;

    const int32_t chunkSize = fudo::core::GetChunkSizeInCells(TerrainSpace);
    const CellBox firstChunk{ CellCoord{ 0, 0, 0 }, CellCoord{ chunkSize - 1, chunkSize - 1, chunkSize - 1 } };
    FillAndApply(terrain, firstChunk, Stone);
    reader.Read(terrain);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ ChunkCoord{ 0, 0, 0 } });
    CHECK(terrain.GetRevision() == 1); // One record for the chunk, not one per cell

    // A box over both chunks changes only the second one, since the first is already stone
    const CellBox twoChunks{ CellCoord{ 0, 0, 0 }, CellCoord{ 2 * chunkSize - 1, chunkSize - 1, chunkSize - 1 } };
    FillAndApply(terrain, twoChunks, Stone);
    reader.Read(terrain);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ ChunkCoord{ 1, 0, 0 } });

    // Filling it again changes nothing
    const uint64_t revision = terrain.GetRevision();
    FillAndApply(terrain, twoChunks, Stone);
    CHECK(terrain.GetRevision() == revision);
}

TEST_CASE("A box can reach the smallest and largest cell coordinates", "[terrain]")
{
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    Terrain terrain = MakeTerrain();

    FillAndApply(terrain, CellBox{ CellCoord{ Highest - 1, Highest - 1, Highest - 1 }, CellCoord{ Highest, Highest, Highest } }, Stone);
    CHECK(terrain.GetMaterial(CellCoord{ Highest, Highest, Highest }) == Stone);
    CHECK(terrain.GetMaterial(CellCoord{ Highest - 1, Highest - 1, Highest - 1 }) == Stone);
    CHECK(terrain.GetMaterial(CellCoord{ Highest - 2, Highest, Highest }) == EmptyMaterialId);

    FillAndApply(terrain, CellBox{ CellCoord{ Lowest, Lowest, Lowest }, CellCoord{ Lowest + 1, Lowest + 1, Lowest + 1 } }, Stone);
    CHECK(terrain.GetMaterial(CellCoord{ Lowest, Lowest, Lowest }) == Stone);
    CHECK(terrain.GetMaterial(CellCoord{ Lowest + 1, Lowest + 1, Lowest + 1 }) == Stone);
    CHECK(terrain.GetMaterial(CellCoord{ Lowest + 2, Lowest, Lowest }) == EmptyMaterialId);

    CHECK(terrain.GetChunkCount() == 2);
}

TEST_CASE("An empty box is rejected and not queued", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const fudo::core::ValidationResult result = terrain.Enqueue(FillBoxCommand{ CellBox{ CellCoord{ 1, 0, 0 }, CellCoord{ 0, 0, 0 } }, Stone });
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::InvalidArgument);

    terrain.ApplyCommands();
    CHECK(terrain.GetChunkCount() == 0);
    CHECK(terrain.GetRevision() == 0);
}

TEST_CASE("Box fills and cell edits are applied in the order they were queued", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const CellBox box{ CellCoord{ 0, 0, 0 }, CellCoord{ 3, 3, 0 } };
    const CellCoord before{ 1, 1, 0 };
    const CellCoord after{ 2, 2, 0 };

    Enqueue(terrain, SetMaterialCommand{ before, Sand }); // Overwritten by the box
    Enqueue(terrain, FillBoxCommand{ box, Stone });
    Enqueue(terrain, SetMaterialCommand{ after, Sand }); // Overwrites the box
    terrain.ApplyCommands();

    CHECK(terrain.GetMaterial(before) == Stone);
    CHECK(terrain.GetMaterial(after) == Sand);
    CHECK(terrain.GetMaterial(CellCoord{ 0, 0, 0 }) == Stone);
}

TEST_CASE("The ground is the top of the highest solid cell of a column, with its material", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    const MaterialRegistry materials = MakeMaterials();
    const ColumnCoord column{ -3, 5 };
    const auto setCell = [&](int32_t z, MaterialId material) { SetAndApply(terrain, CellCoord{ column.X, column.Y, z }, material); };

    CHECK_FALSE(terrain.FindGround(column, materials).has_value());

    // Chunks created in no particular order of height, with gaps between them
    setCell(1, Stone);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ 2 * TerrainSpace.CellSize, Stone });
    setCell(-50, Sand);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ 2 * TerrainSpace.CellSize, Stone });
    setCell(100, Stone);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ 101 * TerrainSpace.CellSize, Stone });
    setCell(30, Stone);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ 101 * TerrainSpace.CellSize, Stone });

    // The next columns are not affected, in the same chunk or another
    CHECK_FALSE(terrain.FindGround(ColumnCoord{ column.X + 1, column.Y }, materials).has_value());
    CHECK_FALSE(terrain.FindGround(ColumnCoord{ column.X, column.Y - 2 }, materials).has_value());

    // Digging below the ground (a tunnel) changes nothing. A material that is not solid is not ground.
    setCell(30, EmptyMaterialId);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ 101 * TerrainSpace.CellSize, Stone });
    setCell(100, Leaves);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ 2 * TerrainSpace.CellSize, Stone });
    setCell(1, EmptyMaterialId);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ -49 * TerrainSpace.CellSize, Sand });
    setCell(-50, EmptyMaterialId);
    CHECK_FALSE(terrain.FindGround(column, materials).has_value());
}

TEST_CASE("The ground is as high as the highest solid cell is filled", "[terrain]")
{
    constexpr uint8_t PartFill = 51;
    Terrain terrain = MakeTerrain();
    const MaterialRegistry materials = MakeMaterials();
    const ColumnCoord column{ 2, -1 };
    const auto setCell = [&](int32_t z, MaterialId material, uint8_t fill) {
        Enqueue(terrain, SetMaterialCommand{ CellCoord{ column.X, column.Y, z }, material, fill });
        terrain.ApplyCommands();
    };

    // On a full cell, in the next chunk up
    setCell(3, Stone, FullFill);
    setCell(4, Sand, PartFill);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ (4 + GetFillRatio(PartFill)) * TerrainSpace.CellSize, Sand });

    // The smallest fill still counts, and a full cell reaches the bottom of the cell above
    setCell(4, Sand, 1);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ (4 + GetFillRatio(1)) * TerrainSpace.CellSize, Sand });
    setCell(4, Sand, FullFill);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ 5 * TerrainSpace.CellSize, Sand });

    // A material that is not solid is not ground, however much it fills
    setCell(5, Leaves, PartFill);
    CHECK(terrain.FindGround(column, materials) == TerrainGround{ 5 * TerrainSpace.CellSize, Sand });
}

TEST_CASE("The ground can be at the smallest and largest cell coordinates", "[terrain]")
{
    constexpr int32_t First = std::numeric_limits<int32_t>::min();
    constexpr int32_t Last = std::numeric_limits<int32_t>::max();
    Terrain terrain = MakeTerrain();
    const MaterialRegistry materials = MakeMaterials();

    SetAndApply(terrain, CellCoord{ First, Last, First }, Stone);
    CHECK(terrain.FindGround(ColumnCoord{ First, Last }, materials)
        == TerrainGround{ (static_cast<double>(First) + 1.0) * TerrainSpace.CellSize, Stone });
    SetAndApply(terrain, CellCoord{ First, Last, Last }, Stone);
    CHECK(terrain.FindGround(ColumnCoord{ First, Last }, materials)
        == TerrainGround{ (static_cast<double>(Last) + 1.0) * TerrainSpace.CellSize, Stone });
}

TEST_CASE("The gaps of a column are the open spaces over its solid cells, from the highest to the lowest", "[terrain]")
{
    constexpr uint8_t PartFill = 51;
    Terrain terrain = MakeTerrain();
    const ColumnCoord column{ -3, 5 };
    const ColumnBox columns{ column, column };
    const auto setCell = [&](int32_t z, MaterialId material, uint8_t fill = FullFill) {
        Enqueue(terrain, SetMaterialCommand{ CellCoord{ column.X, column.Y, z }, material, fill });
        terrain.ApplyCommands();
    };

    // Nothing solid, so there is no floor
    CHECK(GetGaps(terrain, columns).empty());
    setCell(2, Leaves);
    CHECK(GetGaps(terrain, columns).empty());

    // The ground only. What is under it is not a gap
    setCell(1, Stone, PartFill);
    CHECK(GetGaps(terrain, columns) == std::vector{ MakeOpenGap(1, PartFill) });

    // A bridge in the same chunk column, with chunks that do not exist in between.
    // The leaves under it do not close the gap, and its underside is the bottom of its cell even if it is partly filled
    setCell(30, Sand, PartFill);
    CHECK(GetGaps(terrain, columns) == std::vector{ MakeOpenGap(30, PartFill), MakeGap(1, PartFill, 30) });

    // A tunnel below the ground
    setCell(-10, Stone);
    CHECK(GetGaps(terrain, columns) == std::vector{ MakeOpenGap(30, PartFill), MakeGap(1, PartFill, 30), MakeGap(-10, FullFill, 1) });

    // Without the ground, the bridge and the bottom of the tunnel are left
    setCell(1, EmptyMaterialId);
    CHECK(GetGaps(terrain, columns) == std::vector{ MakeOpenGap(30, PartFill), MakeGap(-10, FullFill, 30) });

    // The next column is not affected
    const ColumnCoord nextColumn{ column.X + 1, column.Y };
    CHECK(GetGaps(terrain, ColumnBox{ nextColumn, nextColumn }).empty());
}

TEST_CASE("A gap needs a cell that is open completely", "[terrain]")
{
    constexpr uint8_t PartFill = 51;
    // The ceiling is at the bottom of a chunk, or inside one
    const int32_t ceilingZ = GENERATE(4, 6);
    CAPTURE(ceilingZ);
    Terrain terrain = MakeTerrain();
    const ColumnBox columns{ ColumnCoord{ 0, 0 }, ColumnCoord{ 0, 0 } };
    SetAndApply(terrain, CellCoord{ 0, 0, ceilingZ }, Stone);

    // The open part of the cell right under the ceiling is not a gap
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ 0, 0, ceilingZ - 1 }, Stone, PartFill });
    terrain.ApplyCommands();
    CHECK(GetGaps(terrain, columns) == std::vector{ MakeOpenGap(ceilingZ, FullFill) });

    // One open cell is
    SetAndApply(terrain, CellCoord{ 0, 0, ceilingZ - 1 }, EmptyMaterialId);
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ 0, 0, ceilingZ - 2 }, Stone, PartFill });
    terrain.ApplyCommands();
    CHECK(GetGaps(terrain, columns) == std::vector{ MakeOpenGap(ceilingZ, FullFill), MakeGap(ceilingZ - 2, PartFill, ceilingZ) });
}

TEST_CASE("The gaps of several columns go through all of them", "[terrain]")
{
    constexpr uint8_t LowFill = 51;
    constexpr uint8_t HighFill = 204;
    Terrain terrain = MakeTerrain();
    // 2 x 2 columns across a corner of four chunks
    const ColumnBox columns{ ColumnCoord{ -1, -1 }, ColumnCoord{ 0, 0 } };

    // The highest fill at the height of the floor counts
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ -1, -1, 0 }, Stone, LowFill });
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ 0, 0, 0 }, Stone, HighFill });
    // One solid cell closes its height, also in a chunk that the other columns do not have
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ 0, -1, 9 }, Stone });
    terrain.ApplyCommands();
    CHECK(GetGaps(terrain, columns) == std::vector{ MakeOpenGap(9, FullFill), MakeGap(0, HighFill, 9) });

    // Each of the columns has open cells, but no height is open in both
    Enqueue(terrain, FillBoxCommand{ CellBox{ CellCoord{ -1, 0, 1 }, CellCoord{ -1, 0, 4 } }, Stone });
    Enqueue(terrain, FillBoxCommand{ CellBox{ CellCoord{ 0, 0, 5 }, CellCoord{ 0, 0, 8 } }, Stone });
    terrain.ApplyCommands();
    CHECK(GetGaps(terrain, columns) == std::vector{ MakeOpenGap(9, FullFill) });

    // Cells outside the columns do not count
    SetAndApply(terrain, CellCoord{ 1, 0, 20 }, Stone);
    CHECK(GetGaps(terrain, columns) == std::vector{ MakeOpenGap(9, FullFill) });
}

TEST_CASE("The gaps can reach the smallest and largest cell coordinates", "[terrain]")
{
    constexpr int32_t First = std::numeric_limits<int32_t>::min();
    constexpr int32_t Last = std::numeric_limits<int32_t>::max();
    Terrain terrain = MakeTerrain();
    SetAndApply(terrain, CellCoord{ Last, First, First }, Stone);
    SetAndApply(terrain, CellCoord{ Last - 1, First, Last }, Stone);

    // In double, since the top of the highest cell does not fit in int32_t
    const double floor = (static_cast<double>(First) + 1.0) * TerrainSpace.CellSize;
    const double ceiling = static_cast<double>(Last) * TerrainSpace.CellSize;
    CHECK(GetGaps(terrain, ColumnBox{ ColumnCoord{ Last - 1, First }, ColumnCoord{ Last, First } })
        == std::vector{ TerrainGap{ ceiling + TerrainSpace.CellSize, NoCeiling }, TerrainGap{ floor, ceiling } });
}

TEST_CASE("The gaps of random terrain are the ones found cell by cell", "[terrain]")
{
    constexpr int32_t Size = 7;
    constexpr int32_t Height = 24;
    std::mt19937 random(12345);
    // Taken from the generator directly, since the standard distributions differ between libraries
    const auto getRandom = [&random](uint32_t count) { return static_cast<int32_t>(random() % count); };

    Terrain terrain = MakeTerrain();
    const MaterialRegistry materials = MakeMaterials();
    for (int32_t i = 0; i < 200; ++i)
    {
        const CellCoord cell{ getRandom(Size), getRandom(Size), getRandom(Height) };
        const auto material = static_cast<MaterialId>(getRandom(4));
        Enqueue(terrain, SetMaterialCommand{ cell, material, static_cast<uint8_t>(getRandom(FullFill + 1)) });
    }
    terrain.ApplyCommands();

    for (int32_t i = 0; i < 100; ++i)
    {
        const ColumnCoord min{ getRandom(Size), getRandom(Size) };
        const ColumnBox columns{ min, ColumnCoord{ min.X + getRandom(3), min.Y + getRandom(3) } };
        CAPTURE(columns.Min, columns.Max);

        std::vector<TerrainGap> expected;
        double highestGround = -NoCeiling;
        double ceiling = NoCeiling;
        int32_t openCount = 1;
        for (int32_t z = Height - 1; z >= 0; --z)
        {
            uint8_t fill = 0;
            for (int32_t y = columns.Min.Y; y <= columns.Max.Y; ++y)
            {
                for (int32_t x = columns.Min.X; x <= columns.Max.X; ++x)
                {
                    const TerrainCell cell = terrain.GetCell(CellCoord{ x, y, z });
                    fill = std::max(fill, materials.Get(cell.Material).IsSolid ? cell.Fill : uint8_t{ 0 });
                    if (const std::optional<TerrainGround> ground = terrain.FindGround(ColumnCoord{ x, y }, materials); ground.has_value())
                    {
                        highestGround = std::max(highestGround, ground->Height);
                    }
                }
            }
            if (fill == 0)
            {
                ++openCount;
                continue;
            }
            if (openCount > 0)
            {
                expected.push_back(TerrainGap{ (z + GetFillRatio(fill)) * TerrainSpace.CellSize, ceiling });
            }
            ceiling = z * TerrainSpace.CellSize;
            openCount = 0;
        }

        const std::vector<TerrainGap> gaps = GetGaps(terrain, columns);
        REQUIRE(gaps == expected);
        // The highest gap stands on the ground
        REQUIRE((gaps.empty() ? -NoCeiling : gaps.front().Floor) == highestGround);
    }
}

#if FUDO_ENABLE_ASSERTS
TEST_CASE("An empty box of columns asserts and has no gaps", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    SetAndApply(terrain, CellCoord{ 0, 0, 0 }, Stone);
    const ScopedAssertSpy spy;
    CHECK(GetGaps(terrain, fudo::core::EmptyColumnBox).empty());
    CHECK(spy.GetFailureCount() == 1);
}
#endif

TEST_CASE("The solid share counts the solid cells of a box by their fill", "[terrain]")
{
    constexpr uint8_t PartFill = 51;
    Terrain terrain = MakeTerrain();
    const MaterialRegistry materials = MakeMaterials();
    // 2 x 2 x 2 cells across a corner of eight chunks, so each cell is in its own chunk
    const CellBox box{ CellCoord{ -1, -1, -1 }, CellCoord{ 0, 0, 0 } };
    constexpr double CellCount = 8.0;

    // No chunks, then one full solid cell
    CHECK(terrain.GetSolidShare(box, materials) == 0.0);
    SetAndApply(terrain, CellCoord{ -1, -1, -1 }, Stone);
    CHECK(terrain.GetSolidShare(box, materials) == Approx(1.0 / CellCount));

    // A partly filled cell counts by its fill. A material that is not solid does not count
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ 0, 0, 0 }, Sand, PartFill });
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ 0, -1, 0 }, Leaves });
    terrain.ApplyCommands();
    CHECK(terrain.GetSolidShare(box, materials) == Approx((1.0 + GetFillRatio(PartFill)) / CellCount));

    // Cells outside the box do not count
    SetAndApply(terrain, CellCoord{ 1, 0, 0 }, Stone);
    CHECK(terrain.GetSolidShare(box, materials) == Approx((1.0 + GetFillRatio(PartFill)) / CellCount));

    // A box that solid cells fill to the top gives exactly 1, also a box of one cell
    FillAndApply(terrain, box, Stone);
    CHECK(terrain.GetSolidShare(box, materials) == 1.0);
    CHECK(terrain.GetSolidShare(CellBox{ box.Min, box.Min }, materials) == 1.0);
}

TEST_CASE("The solid share of a box can reach the smallest and largest cell coordinates", "[terrain]")
{
    constexpr int32_t First = std::numeric_limits<int32_t>::min();
    constexpr int32_t Last = std::numeric_limits<int32_t>::max();
    Terrain terrain = MakeTerrain();
    const MaterialRegistry materials = MakeMaterials();

    SetAndApply(terrain, CellCoord{ First, Last, First }, Stone);
    const CellBox box{ CellCoord{ First, Last - 1, First }, CellCoord{ First + 1, Last, First + 1 } };
    CHECK(terrain.GetSolidShare(box, materials) == Approx(1.0 / 8.0));
}

TEST_CASE("The blocked share sees a box through along an axis, and a partly filled cell blocks the lower part of its side", "[terrain]")
{
    constexpr uint8_t LowFill = 51;
    constexpr uint8_t HighFill = 153;
    Terrain terrain = MakeTerrain();
    const MaterialRegistry materials = MakeMaterials();
    // 2 x 2 x 2 cells across a corner of eight chunks, so the cells of each line are in two chunks
    const CellBox box{ CellCoord{ -1, -1, -1 }, CellCoord{ 0, 0, 0 } };
    constexpr double LineCount = 4.0;

    // No chunks
    for (int32_t axis = 0; axis < CellCoord::AxisCount; ++axis)
    {
        CHECK(terrain.GetBlockedShare(box, axis, materials) == 0.0);
    }

    // One full solid cell blocks one line along every axis, wherever it is on the line
    SetAndApply(terrain, CellCoord{ 0, -1, -1 }, Stone);
    for (int32_t axis = 0; axis < CellCoord::AxisCount; ++axis)
    {
        CHECK(terrain.GetBlockedShare(box, axis, materials) == Approx(1.0 / LineCount));
    }

    // Two partly filled cells on one line along X: the fuller one blocks it. Along Z, each blocks its line completely
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ -1, 0, 0 }, Sand, LowFill });
    Enqueue(terrain, SetMaterialCommand{ CellCoord{ 0, 0, 0 }, Sand, HighFill });
    terrain.ApplyCommands();
    CHECK(terrain.GetBlockedShare(box, AxisX, materials) == Approx((1.0 + GetFillRatio(HighFill)) / LineCount));
    CHECK(terrain.GetBlockedShare(box, AxisZ, materials) == Approx(3.0 / LineCount));

    // A material that is not solid does not block, and cells outside the box do not count
    SetAndApply(terrain, CellCoord{ -1, -1, 0 }, Leaves);
    SetAndApply(terrain, CellCoord{ -1, -1, 1 }, Stone);
    CHECK(terrain.GetBlockedShare(box, AxisZ, materials) == Approx(3.0 / LineCount));

    // A wall one cell thick across the lines along Y closes them exactly, even though the box is only half solid
    FillAndApply(terrain, CellBox{ CellCoord{ -1, 0, -1 }, CellCoord{ 0, 0, 0 } }, Stone);
    CHECK(terrain.GetBlockedShare(box, AxisY, materials) == 1.0);
    CHECK(terrain.GetSolidShare(box, materials) < 1.0);
}

TEST_CASE("Trace finds the first filled cell and the cell before it", "[terrain]")
{
    Terrain terrain = MakeTerrain();
    SetAndApply(terrain, CellCoord{ 5, 0, 0 }, Stone);
    SetAndApply(terrain, CellCoord{ 8, 0, 0 }, Sand);
    const auto getCenter = [](int32_t x, int32_t y) { return fudo::core::CellToWorldCenter(TerrainSpace, CellCoord{ x, y, 0 }); };

    SECTION("From the first side that the segment meets")
    {
        const std::optional<TerrainHit> forward = terrain.Trace(getCenter(-3, 0), getCenter(12, 0));
        REQUIRE(forward.has_value());
        CHECK(forward->Cell == CellCoord{ 5, 0, 0 });
        CHECK(forward->CellBefore == CellCoord{ 4, 0, 0 });

        const std::optional<TerrainHit> backward = terrain.Trace(getCenter(12, 0), getCenter(-3, 0));
        REQUIRE(backward.has_value());
        CHECK(backward->Cell == CellCoord{ 8, 0, 0 });
        CHECK(backward->CellBefore == CellCoord{ 9, 0, 0 });
    }
    SECTION("A segment that starts inside a filled cell hits that cell")
    {
        const std::optional<TerrainHit> hit = terrain.Trace(getCenter(5, 0), getCenter(12, 0));
        REQUIRE(hit.has_value());
        CHECK(hit->Cell == CellCoord{ 5, 0, 0 });
        CHECK(hit->CellBefore == hit->Cell);
    }
    SECTION("A partly filled cell is hit as a whole, also above its filled part")
    {
        Enqueue(terrain, SetMaterialCommand{ CellCoord{ 5, 0, 0 }, Stone, 1 });
        terrain.ApplyCommands();
        const std::optional<TerrainHit> hit = terrain.Trace(getCenter(-3, 0), getCenter(12, 0));
        REQUIRE(hit.has_value());
        CHECK(hit->Cell == CellCoord{ 5, 0, 0 });
    }
    SECTION("Nothing on the segment")
    {
        CHECK_FALSE(terrain.Trace(getCenter(-3, 0), getCenter(4, 0)).has_value());
        CHECK_FALSE(terrain.Trace(getCenter(-3, 1), getCenter(12, 1)).has_value());
    }
    SECTION("An end outside the range of cell coordinates, even behind a filled cell")
    {
        CHECK_FALSE(terrain.Trace(getCenter(-3, 0), WorldPos{ 1.0e300, 0.25, 0.25 }).has_value());
        CHECK_FALSE(terrain.Trace(WorldPos{ std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0 }, getCenter(12, 0)).has_value());
    }
}

TEST_CASE("The terrain can be filled with the cells of a shape", "[terrain]")
{
    // A beam above flat ground
    constexpr fudo::core::CapsuleShape Beam{ WorldPos{ -3.0, 0.0, 3.0 }, WorldPos{ 3.0, 0.0, 3.0 }, 0.5 };
    constexpr CellBox Area{ CellCoord{ -4, -4, 0 }, CellCoord{ 3, 3, 15 } };
    const std::vector<double> groundHeights(64, 1.0);
    Terrain terrain = MakeTerrain();
    // The highest cell of a column is filled up to the top. The shapes do not overlap, so the cells need no merging
    const auto fill = [&terrain](const CellBox& column, double top) {
        const double highestBottom = fudo::core::CellToWorld(TerrainSpace, column.Max).Z;
        Enqueue(terrain, FillBoxCommand{ column, Stone });
        Enqueue(terrain, SetMaterialCommand{ column.Max, Stone, MakeFill((top - highestBottom) / TerrainSpace.CellSize) });
    };

    REQUIRE(ForEachCellColumnInGround(TerrainSpace, Area, groundHeights, fill).IsSuccess());
    REQUIRE(ForEachCellColumnInShape(TerrainSpace, Beam, fudo::core::ShapeCoverage::CellCenters, Area, fill).IsSuccess());
    terrain.ApplyCommands();

    // The space between the ground and the beam stays empty
    for (const int32_t x : { -4, -1, 0, 3 })
    {
        CHECK(terrain.GetMaterial(CellCoord{ x, 0, 1 }) == Stone);
        CHECK(terrain.GetMaterial(CellCoord{ x, 0, 2 }) == EmptyMaterialId);
        CHECK(terrain.GetMaterial(CellCoord{ x, 0, 4 }) == EmptyMaterialId);
        CHECK(terrain.GetMaterial(CellCoord{ x, 0, 5 }) == Stone);
        CHECK(terrain.GetMaterial(CellCoord{ x, 0, 6 }) == Stone);
        CHECK(terrain.GetMaterial(CellCoord{ x, 0, 7 }) == EmptyMaterialId);
    }
    // The top of the beam at the center of the column (0.25 m from its axis), in the cell from 3.0 m
    const double beamTop = 3.0 + std::sqrt(Beam.Radius * Beam.Radius - 0.25 * 0.25);
    const uint8_t beamFill = MakeFill((beamTop - 3.0) / TerrainSpace.CellSize);
    CHECK(beamFill < FullFill);
    CHECK(terrain.FindGround(ColumnCoord{ 0, 0 }, MakeMaterials()) == TerrainGround{ (6 + GetFillRatio(beamFill)) * TerrainSpace.CellSize, Stone });
    CHECK(terrain.FindGround(ColumnCoord{ 0, 3 }, MakeMaterials()) == TerrainGround{ 1.0, Stone });
}
