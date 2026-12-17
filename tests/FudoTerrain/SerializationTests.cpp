// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "Fakes/AssertSpy.h"
#include "Support/CoreStringMakers.h"
#include "Support/TerrainStringMakers.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/ChangeTracker.h"
#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Serialization.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/terrain/TerrainCell.h"

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ChunkView;
using fudo::core::ColumnCoord;
using fudo::core::EmptyMaterialId;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::MaterialDef;
using fudo::core::MaterialId;
using fudo::core::MaterialRegistry;
using fudo::terrain::Deserialize;
using fudo::terrain::EditCommand;
using fudo::terrain::FillBoxCommand;
using fudo::terrain::FullFill;
using fudo::terrain::GetSerializedSize;
using fudo::terrain::Serialize;
using fudo::terrain::SetMaterialCommand;
using fudo::terrain::Terrain;
using fudo::terrain::TerrainCell;
using fudo::terrain::TerrainChunkChange;
using fudo::terrain::TerrainDesc;

namespace
{
using Bytes = std::vector<std::byte>;

/** 4 cells per chunk side. */
constexpr TerrainDesc Desc{ GridSpace{ 0.5, 2 }, 64 };

/** 1 cell per chunk, so the bytes of a test are easy to write by hand. */
constexpr TerrainDesc SmallChunks{ GridSpace{ 0.5, 0 }, 16 };

constexpr MaterialId Stone = 1;
constexpr MaterialId Sand = 2;
constexpr MaterialId LargestId = fudo::core::MaxMaterialId;
constexpr MaterialId Unregistered = 99;

// The sizes of the parts of the format (see TerrainSerialization.cpp)

constexpr std::size_t HeaderSize = 24;
constexpr std::size_t ChunkCoordSize = 12;
constexpr std::size_t RunSize = 7;

MaterialRegistry MakeMaterials()
{
    fudo::core::Result<MaterialRegistry> materials = MaterialRegistry::Create(MaterialDef{ EmptyMaterialId, "Air", false });
    REQUIRE(materials.HasValue());
    for (const MaterialId id : { Stone, Sand, LargestId })
    {
        REQUIRE(materials->Register(MaterialDef{ id, "Solid", true }).IsSuccess());
    }
    return std::move(*materials);
}

Terrain MakeTerrain(const TerrainDesc& desc, std::initializer_list<EditCommand> edits)
{
    fudo::core::Result<Terrain> terrain = Terrain::Create(desc);
    REQUIRE(terrain.HasValue());
    for (const EditCommand& edit : edits)
    {
        REQUIRE(terrain->Enqueue(edit).IsSuccess());
    }
    terrain->ApplyCommands();
    return std::move(*terrain);
}

/** A terrain with several materials and fills, in chunks on both sides of the origin. */
Terrain MakeMixedTerrain()
{
    return MakeTerrain(Desc,
        {
            FillBoxCommand{ CellBox{ CellCoord{ -6, -5, -7 }, CellCoord{ 9, 3, 1 } }, Stone },
            FillBoxCommand{ CellBox{ CellCoord{ 0, 0, 0 }, CellCoord{ 2, 2, 5 } }, Sand },
            FillBoxCommand{ CellBox{ CellCoord{ -6, -5, 2 }, CellCoord{ -1, 3, 2 } }, Stone, 100 },
            SetMaterialCommand{ CellCoord{ 1, 1, 1 }, EmptyMaterialId },
            SetMaterialCommand{ CellCoord{ 1, 1, 6 }, Sand, 1 },
            SetMaterialCommand{ CellCoord{ 100, -100, 50 }, LargestId },
        });
}

Bytes ToBytes(const Terrain& terrain)
{
    Bytes data(GetSerializedSize(terrain));
    Serialize(terrain, data);
    return data;
}

/** Bytes from numbers, as they are written in the format (little-endian). */
Bytes MakeBytes(std::initializer_list<int> values)
{
    Bytes data;
    for (const int value : values)
    {
        data.push_back(static_cast<std::byte>(value));
    }
    return data;
}

void Append(Bytes& data, const Bytes& more)
{
    data.insert(data.end(), more.begin(), more.end());
}

/** The header of data for SmallChunks. */
Bytes MakeSmallHeader(int chunkCount)
{
    Bytes data = MakeBytes({ 'F', 'U', 'D', 'T' });
    Append(data, MakeBytes({ 2, 0, 0, 0 }));                   // Version
    Append(data, MakeBytes({ 0, 0, 0, 0, 0, 0, 0xE0, 0x3F })); // 0.5 as a double
    Append(data, MakeBytes({ 0, 0, 0, 0 }));                   // ChunkShift
    Append(data, MakeBytes({ chunkCount, 0, 0, 0 }));
    return data;
}

/** Checks that every chunk of one terrain has the same cells in the other. */
void CheckChunksAreIn(const Terrain& terrain, const Terrain& other)
{
    for (int32_t i = 0; i < terrain.GetChunkCount(); ++i)
    {
        const ChunkView<TerrainCell> view = terrain.GetChunkView(i);
        CAPTURE(view.GetCoord());
        const CellCoord origin = ChunkToCell(terrain.GetSpace(), view.GetCoord());
        for (int32_t cell = 0; cell < GetCellsPerChunk(terrain.GetSpace()); ++cell)
        {
            const CellCoord coord = origin + IndexToLocal(terrain.GetSpace(), cell);
            if (terrain.GetCell(coord) != other.GetCell(coord))
            {
                CAPTURE(coord);
                REQUIRE(terrain.GetCell(coord) == other.GetCell(coord));
            }
        }
    }
}

void CheckRejected(const TerrainDesc& desc, const Bytes& data, std::string_view message)
{
    const fudo::core::Result<Terrain> terrain = Deserialize(desc, MakeMaterials(), data);
    REQUIRE(terrain.HasError());
    CHECK(terrain.GetError().Code == ErrorCode::InvalidData);
    CHECK(std::string_view(terrain.GetError().Message) == message);
}
} // namespace

TEST_CASE("Deserialize gives back the cells that were serialized", "[terrain][serialization]")
{
    const Terrain terrain = MakeMixedTerrain();
    const fudo::core::Result<Terrain> copy = Deserialize(Desc, MakeMaterials(), ToBytes(terrain));
    REQUIRE(copy.HasValue());
    CHECK(copy->GetChunkCount() == terrain.GetChunkCount());
    CheckChunksAreIn(terrain, *copy);
    CheckChunksAreIn(*copy, terrain);
    CHECK(ToBytes(*copy) == ToBytes(terrain));
}

TEST_CASE("A terrain without any cells is serialized as only a header", "[terrain][serialization]")
{
    const Bytes data = ToBytes(MakeTerrain(Desc, {}));
    CHECK(data.size() == HeaderSize);
    const fudo::core::Result<Terrain> copy = Deserialize(Desc, MakeMaterials(), data);
    REQUIRE(copy.HasValue());
    CHECK(copy->GetChunkCount() == 0);
}

TEST_CASE("The bytes of the format do not change", "[terrain][serialization]")
{
    // If this fails, data that was saved before cannot be read anymore, and FormatVersion has to be increased
    const Terrain terrain = MakeTerrain(SmallChunks,
        {
            SetMaterialCommand{ CellCoord{ 3, 2, 1 }, 0x0102, 0x80 },
            SetMaterialCommand{ CellCoord{ -1, 0, 0 }, Stone },
        });
    Bytes expected = MakeSmallHeader(2);
    // X, Y and Z of the chunk, then its material, its fill and the number of cells
    Append(expected, MakeBytes({ 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0xFF, 1, 0, 0, 0 }));
    Append(expected, MakeBytes({ 3, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 2, 1, 0x80, 1, 0, 0, 0 }));
    CHECK(ToBytes(terrain) == expected);
}

TEST_CASE("Terrains with the same cells give the same bytes", "[terrain][serialization]")
{
    const CellBox left{ CellCoord{ -8, 0, 0 }, CellCoord{ -1, 3, 3 } };
    const CellBox right{ CellCoord{ 0, 0, 0 }, CellCoord{ 7, 3, 3 } };
    const Terrain terrain = MakeTerrain(Desc, { FillBoxCommand{ left, Stone }, FillBoxCommand{ right, Sand } });

    SECTION("Made in another order")
    {
        const Terrain other = MakeTerrain(Desc, { FillBoxCommand{ right, Sand }, FillBoxCommand{ left, Stone } });
        CHECK(ToBytes(other) == ToBytes(terrain));
    }

    SECTION("With other fills")
    {
        const Terrain other = MakeTerrain(Desc, { FillBoxCommand{ left, Stone }, FillBoxCommand{ right, Sand, FullFill - 1 } });
        CHECK(ToBytes(other) != ToBytes(terrain));
    }

    SECTION("With a chunk where everything was dug away")
    {
        const CellCoord far{ 100, 100, 100 };
        const Terrain other = MakeTerrain(Desc,
            {
                FillBoxCommand{ left, Stone },
                FillBoxCommand{ right, Sand },
                SetMaterialCommand{ far, Stone },
                SetMaterialCommand{ far, EmptyMaterialId },
            });
        REQUIRE(other.GetChunkCount() == terrain.GetChunkCount() + 1);
        CHECK(ToBytes(other) == ToBytes(terrain));
    }
}

TEST_CASE("Queued edits are not serialized", "[terrain][serialization]")
{
    Terrain terrain = MakeMixedTerrain();
    const Bytes before = ToBytes(terrain);
    REQUIRE(terrain.Enqueue(SetMaterialCommand{ CellCoord{ 0, 0, 0 }, EmptyMaterialId }).IsSuccess());
    CHECK(ToBytes(terrain) == before);
}

TEST_CASE("A chunk of one kind of cell takes one run", "[terrain][serialization]")
{
    const Terrain terrain = MakeTerrain(Desc, { FillBoxCommand{ CellBox{ CellCoord{ 0, 0, 0 }, CellCoord{ 3, 3, 3 } }, Stone } });
    REQUIRE(terrain.GetChunkCount() == 1);
    CHECK(GetSerializedSize(terrain) == HeaderSize + ChunkCoordSize + RunSize);
}

TEST_CASE("A deserialized terrain works like one made with edits", "[terrain][serialization]")
{
    const Terrain original = MakeMixedTerrain();
    const MaterialRegistry materials = MakeMaterials();
    fudo::core::Result<Terrain> terrain = Deserialize(Desc, materials, ToBytes(original));
    REQUIRE(terrain.HasValue());

    SECTION("Readers get every chunk as changed")
    {
        int32_t changeCount = 0;
        const fudo::core::ChangeReadResult result = terrain->ForEachChangedChunk(0, [&changeCount](const TerrainChunkChange&) { ++changeCount; });
        CHECK_FALSE(result.NeedsFullRebuild);
        CHECK(changeCount == terrain->GetChunkCount());
    }

    SECTION("It knows the height of the ground")
    {
        const ColumnCoord column{ 1, 1 };
        const std::optional<double> height = terrain->FindGroundHeight(column, materials);
        REQUIRE(height.has_value());
        CHECK(height == original.FindGroundHeight(column, materials));
    }

    SECTION("It can be edited")
    {
        const CellCoord cell{ 0, 0, 0 };
        REQUIRE(terrain->Enqueue(SetMaterialCommand{ cell, EmptyMaterialId }).IsSuccess());
        terrain->ApplyCommands();
        CHECK(terrain->GetMaterial(cell) == EmptyMaterialId);
    }
}

TEST_CASE("Deserialize rejects data that ends too early", "[terrain][serialization]")
{
    const Bytes data = ToBytes(MakeMixedTerrain());
    const MaterialRegistry materials = MakeMaterials();
    for (std::size_t size = 0; size < data.size(); ++size)
    {
        CAPTURE(size);
        const fudo::core::Result<Terrain> terrain = Deserialize(Desc, materials, std::span(data).first(size));
        REQUIRE(terrain.HasError());
        REQUIRE(terrain.GetError().Code == ErrorCode::InvalidData);
    }
}

TEST_CASE("Deserialize rejects damaged data", "[terrain][serialization]")
{
    const Bytes coord = MakeBytes({ 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 });
    const Bytes run = MakeBytes({ 1, 0, 0xFF, 1, 0, 0, 0 });

    // The data that the cases below change is right
    Bytes data = MakeSmallHeader(1);
    Append(data, coord);
    Append(data, run);
    REQUIRE(Deserialize(SmallChunks, MakeMaterials(), data).HasValue());

    SECTION("Not a terrain")
    {
        data[0] = std::byte{ 'X' };
        CheckRejected(SmallChunks, data, "the data is not a terrain");
    }

    SECTION("Another version")
    {
        data[4] = std::byte{ 1 };
        CheckRejected(SmallChunks, data, "the terrain data has another version of the format");
    }

    SECTION("More bytes than needed")
    {
        data.push_back(std::byte{ 0 });
        CheckRejected(SmallChunks, data, "the terrain data goes on after its last chunk");
    }

    SECTION("A run that is empty or longer than its chunk")
    {
        data[HeaderSize + ChunkCoordSize + 3] = GENERATE(std::byte{ 0 }, std::byte{ 2 });
        CheckRejected(SmallChunks, data, "the terrain data has a run of cells that does not fit in its chunk");
    }

    SECTION("A material that is not registered")
    {
        data[HeaderSize + ChunkCoordSize] = std::byte{ Unregistered };
        CheckRejected(SmallChunks, data, "the terrain data has a material that is not registered");
    }

    SECTION("A cell that is empty with a fill, or filled with nothing")
    {
        const bool hasMaterial = GENERATE(false, true);
        data[HeaderSize + ChunkCoordSize] = hasMaterial ? std::byte{ Stone } : std::byte{ EmptyMaterialId };
        data[HeaderSize + ChunkCoordSize + 2] = hasMaterial ? std::byte{ 0 } : std::byte{ 0xFF };
        CheckRejected(SmallChunks, data, "the terrain data has a cell that is empty with a fill, or filled with nothing");
    }

    SECTION("A chunk that is stored twice")
    {
        data = MakeSmallHeader(2);
        Append(data, coord);
        Append(data, run);
        Append(data, coord);
        Append(data, run);
        CheckRejected(SmallChunks, data, "the chunks of the terrain data are not in order");
    }
}

TEST_CASE("Deserialize rejects a chunk outside the range of cell coordinates", "[terrain][serialization]")
{
    Bytes data = ToBytes(MakeTerrain(Desc, { SetMaterialCommand{ CellCoord{ 0, 0, 0 }, Stone } }));
    data[HeaderSize + 3] = std::byte{ 0x7F }; // The highest byte of X
    CheckRejected(Desc, data, "the terrain data has a chunk outside the range of cell coordinates");
}

TEST_CASE("The chunks at the ends of the range of cell coordinates can be serialized", "[terrain][serialization]")
{
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    const Terrain terrain = MakeTerrain(Desc,
        {
            SetMaterialCommand{ CellCoord{ Lowest, Lowest, Lowest }, Stone },
            SetMaterialCommand{ CellCoord{ Highest, Highest, Highest }, Sand },
        });
    const fudo::core::Result<Terrain> copy = Deserialize(Desc, MakeMaterials(), ToBytes(terrain));
    REQUIRE(copy.HasValue());
    CHECK(copy->GetMaterial(CellCoord{ Lowest, Lowest, Lowest }) == Stone);
    CHECK(copy->GetMaterial(CellCoord{ Highest, Highest, Highest }) == Sand);
}

TEST_CASE("Deserialize rejects data of another GridSpace", "[terrain][serialization]")
{
    const GridSpace space = GENERATE(GridSpace{ 1.0, 2 }, GridSpace{ 0.5, 3 });
    CAPTURE(space.CellSize, space.ChunkShift);
    CheckRejected(TerrainDesc{ space, 16 }, ToBytes(MakeMixedTerrain()), "the terrain data has another GridSpace than TerrainDesc::Space");
}

TEST_CASE("Deserialize fails for an invalid desc", "[terrain][serialization]")
{
    const fudo::core::Result<Terrain> terrain = Deserialize(TerrainDesc{}, MakeMaterials(), ToBytes(MakeMixedTerrain()));
    REQUIRE(terrain.HasError());
    CHECK(terrain.GetError().Code == ErrorCode::InvalidArgument);
}

#if FUDO_ENABLE_ASSERTS
TEST_CASE("Serialize asserts and writes nothing if data has another size", "[terrain][serialization]")
{
    const Terrain terrain = MakeMixedTerrain();
    Bytes data(GetSerializedSize(terrain) + 1, std::byte{ 0xAB });
    const Bytes before = data;
    const fudo::test::ScopedAssertSpy spy;
    Serialize(terrain, data);
    CHECK(spy.GetFailureCount() == 1);
    CHECK(data == before);
}
#endif
