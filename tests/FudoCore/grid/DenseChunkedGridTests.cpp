// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "Fakes/AssertSpy.h"
#include "Support/CoreStringMakers.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::CellPlace;
using fudo::core::ChunkCoord;
using fudo::core::ChunkNeighbors;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnCoord;
using fudo::core::ColumnSpace;
using fudo::core::DenseChunkedGrid;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::Result;
using fudo::core::WorldPos;

namespace
{
/** 8^3 cells per chunk. */
constexpr GridSpace WaterSpace{ 1.0, 3 };

std::vector<ChunkCoord> ChunkOrder(const DenseChunkedGrid<float>& grid)
{
    std::vector<ChunkCoord> order;
    for (int32_t i = 0; i < grid.GetChunkCount(); ++i)
    {
        order.push_back(grid.GetChunkCoord(i));
    }
    return order;
}
} // namespace

TEST_CASE("A new grid has no chunks", "[core][dense-chunked-grid]")
{
    const DenseChunkedGrid<float> grid(WaterSpace);

    CHECK(grid.GetSpace().CellSize == WaterSpace.CellSize);
    CHECK(grid.GetSpace().ChunkShift == WaterSpace.ChunkShift);
    CHECK(GetCellsPerChunk(grid.GetSpace()) == 512);
    CHECK(grid.GetChunkCount() == 0);
    CHECK_FALSE(grid.HasChunk(ChunkCoord{ 0, 0, 0 }));
    CHECK_FALSE(grid.FindChunkIndex(ChunkCoord{ 0, 0, 0 }).has_value());
    CHECK(grid.FindChunkData(ChunkCoord{ 0, 0, 0 }).empty());
    CHECK(grid.TryGet(CellCoord{ 0, 0, 0 }) == nullptr);
}

TEST_CASE("CreateChunk fills every cell with the initial value", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float> grid(WaterSpace);

    const std::span<float> data = grid.CreateChunk(ChunkCoord{ -1, 2, 0 }, 0.25f);
    REQUIRE(data.size() == static_cast<std::size_t>(GetCellsPerChunk(grid.GetSpace())));
    CHECK(grid.GetChunkCount() == 1);
    CHECK(grid.HasChunk(ChunkCoord{ -1, 2, 0 }));
    CHECK(grid.FindChunkData(ChunkCoord{ -1, 2, 0 }).data() == data.data());
    CHECK(std::all_of(data.begin(), data.end(), [](float value) { return value == 0.25f; }));
}

TEST_CASE("Set and Get work across chunk boundaries and negative coordinates", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    // The 2x2x2 cells around the origin are in 8 different chunks
    std::vector<CellCoord> cells;
    ForEachCellInBox(CellBox{ CellCoord{ -1, -1, -1 }, CellCoord{ 0, 0, 0 } }, [&](const CellCoord& cell) {
        cells.push_back(cell);
        (void)grid.CreateChunk(ChunkCoord{ cell.X, cell.Y, cell.Z }, 0.0f); // The chunk of each has the same coordinates
    });
    for (std::size_t i = 0; i < cells.size(); ++i)
    {
        grid.Set(cells[i], static_cast<float>(i + 1));
    }

    for (std::size_t i = 0; i < cells.size(); ++i)
    {
        CAPTURE(cells[i]);
        CHECK(grid.Get(cells[i]) == static_cast<float>(i + 1));
    }

    // Cells next to them are untouched
    CHECK(grid.Get(CellCoord{ -2, -1, -1 }) == 0.0f);
    CHECK(grid.Get(CellCoord{ 1, 0, 0 }) == 0.0f);
    CHECK(grid.Get(CellCoord{ 7, 7, 7 }) == 0.0f);
    CHECK(grid.Get(CellCoord{ -8, -8, -8 }) == 0.0f);
}

TEST_CASE("A cell's value is in its chunk's array at LocalToIndex", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    const std::span<const float> data = grid.CreateChunk(ChunkCoord{ -1, 0, 1 }, 0.0f);

    const CellCoord cell{ -3, 5, 14 }; // local (5, 5, 6) in chunk (-1, 0, 1)
    REQUIRE(fudo::core::CellToChunk(WaterSpace, cell) == ChunkCoord{ -1, 0, 1 });
    grid.Set(cell, 7.0f);

    const auto index = static_cast<std::size_t>(fudo::core::LocalToIndex(WaterSpace, fudo::core::CellToLocal(WaterSpace, cell)));
    CHECK(data[index] == 7.0f);
    CHECK(grid.TryGet(cell) == &data[index]);
}

TEST_CASE("FindCellPlace and GetCellPlace give the chunk and the place in it", "[core][dense-chunked-grid]")
{
    SECTION("In a grid of cells, also at negative coordinates")
    {
        DenseChunkedGrid<float> grid(WaterSpace);
        grid.CreateChunk(ChunkCoord{ 0, 0, 0 }, 0.0f);
        grid.CreateChunk(ChunkCoord{ -1, 0, 0 }, 0.0f);

        const CellCoord cell{ -1, 2, 3 };
        grid.Set(cell, 5.0f);
        const std::optional<CellPlace> place = grid.FindCellPlace(cell);

        REQUIRE(place.has_value());
        CHECK(place->Chunk == 1);
        CHECK(grid.GetChunkData(place->Chunk)[static_cast<std::size_t>(place->Cell)] == 5.0f);
        CHECK(grid.GetCellPlace(cell).Chunk == place->Chunk);
        CHECK(grid.GetCellPlace(cell).Cell == place->Cell);
        CHECK_FALSE(grid.FindCellPlace(CellCoord{ 0, -1, 0 }).has_value());
    }

    SECTION("In a grid of columns")
    {
        DenseChunkedGrid<float, ColumnSpace> grid(ColumnSpace{ 1.0, 3 });
        grid.CreateChunk(ColumnChunkCoord{ 0, 0 }, 0.0f);
        grid.CreateChunk(ColumnChunkCoord{ 0, -1 }, 0.0f);

        const ColumnCoord column{ 2, -3 };
        grid.Set(column, 5.0f);
        const std::optional<CellPlace> place = grid.FindCellPlace(column);

        REQUIRE(place.has_value());
        CHECK(place->Chunk == 1);
        CHECK(grid.GetChunkData(place->Chunk)[static_cast<std::size_t>(place->Cell)] == 5.0f);
        CHECK(grid.GetCellPlace(column).Chunk == place->Chunk);
        CHECK(grid.GetCellPlace(column).Cell == place->Cell);
        CHECK_FALSE(grid.FindCellPlace(ColumnCoord{ -1, 0 }).has_value());
    }
}

TEST_CASE("TryGet returns nullptr for a cell in a chunk that does not exist", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    (void)grid.CreateChunk(ChunkCoord{ 0, 0, 0 }, 1.0f);

    CHECK(grid.TryGet(CellCoord{ 7, 7, 7 }) != nullptr);
    CHECK(grid.TryGet(CellCoord{ 8, 0, 0 }) == nullptr);
    CHECK(grid.TryGet(CellCoord{ -1, 0, 0 }) == nullptr);
}

TEST_CASE("HasChunksOver tells whether every cell of a box is in a chunk", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    grid.CreateChunk(ChunkCoord{ -1, 0, 0 }, 0.0f);
    grid.CreateChunk(ChunkCoord{ 0, 0, 0 }, 0.0f);
    grid.CreateChunk(ChunkCoord{ -1, 0, 1 }, 0.0f);
    grid.CreateChunk(ChunkCoord{ 0, 0, 1 }, 0.0f);

    CHECK(grid.HasChunksOver(CellBox{ CellCoord{ -8, 0, 0 }, CellCoord{ 7, 7, 15 } }));
    CHECK(grid.HasChunksOver(CellBox{ CellCoord{ 3, 3, 3 }, CellCoord{ 3, 3, 3 } }));
    CHECK_FALSE(grid.HasChunksOver(CellBox{ CellCoord{ -9, 0, 0 }, CellCoord{ 7, 7, 15 } }));
    CHECK_FALSE(grid.HasChunksOver(CellBox{ CellCoord{ -8, 0, 0 }, CellCoord{ 7, 8, 15 } }));
    CHECK_FALSE(grid.HasChunksOver(CellBox{ CellCoord{ -8, 0, 0 }, CellCoord{ 7, 7, 16 } }));
    CHECK(grid.HasChunksOver(fudo::core::EmptyCellBox));
}

TEST_CASE("HasChunksOver ends at the largest chunk coordinate", "[core][dense-chunked-grid]")
{
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    DenseChunkedGrid<float> grid(WaterSpace);
    const ChunkCoord last = fudo::core::CellToChunk(WaterSpace, CellCoord{ Highest, Highest, Highest });
    grid.CreateChunk(last, 0.0f);
    CHECK(grid.HasChunksOver(CellBox{ CellCoord{ Highest, Highest, Highest }, CellCoord{ Highest, Highest, Highest } }));
}

TEST_CASE("FindCellsInWorldBox gives the cells of a box only if all are in chunks", "[core][dense-chunked-grid]")
{
    // The chunk has cells 0 to 7 along each axis
    DenseChunkedGrid<float> grid(WaterSpace);
    grid.CreateChunk(ChunkCoord{ 0, 0, 0 }, 0.0f);

    const Result<CellBox> cells = grid.FindCellsInWorldBox(WorldPos{ 0.0, 1.0, 2.0 }, WorldPos{ 8.0, 3.0, 4.0 });
    REQUIRE(cells.HasValue());
    CHECK(cells->Min == CellCoord{ 0, 1, 2 });
    CHECK(cells->Max == CellCoord{ 7, 2, 3 });

    const auto getError = [&grid](const WorldPos& min, const WorldPos& max) { return grid.FindCellsInWorldBox(min, max).GetError().Code; };
    // Between two cell centers
    CHECK(getError(WorldPos{ 0.6, 0.0, 0.0 }, WorldPos{ 1.4, 1.0, 1.0 }) == ErrorCode::InvalidArgument);
    // One cell past the chunk
    CHECK(getError(WorldPos{ 0.0, 0.0, 0.0 }, WorldPos{ 9.0, 1.0, 1.0 }) == ErrorCode::OutOfRange);
    // Outside the range of cell coordinates
    CHECK(getError(WorldPos{ 0.0, 0.0, 0.0 }, WorldPos{ 1.0e300, 1.0, 1.0 }) == ErrorCode::OutOfRange);
}

TEST_CASE("Chunks are visited in creation order", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    const std::vector<ChunkCoord> created{ { 5, 0, 0 }, { -3, 1, 2 }, { 0, 0, 0 }, { 0, -7, 4 } };
    for (const ChunkCoord& chunk : created)
    {
        (void)grid.CreateChunk(chunk, 0.0f);
    }

    CHECK(ChunkOrder(grid) == created);
    for (int32_t i = 0; i < grid.GetChunkCount(); ++i)
    {
        CHECK(grid.GetChunkData(i).data() == grid.FindChunkData(grid.GetChunkCoord(i)).data());
        CHECK(grid.FindChunkIndex(grid.GetChunkCoord(i)) == i);
    }
}

TEST_CASE("RemoveChunk moves the last chunk into its place and keeps the other arrays", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    const ChunkCoord a{ 0, 0, 0 };
    const ChunkCoord b{ 1, 0, 0 };
    const ChunkCoord c{ 2, 0, 0 };
    const ChunkCoord d{ 3, 0, 0 };
    (void)grid.CreateChunk(a, 1.0f);
    (void)grid.CreateChunk(b, 2.0f);
    const std::span<const float> cData = grid.CreateChunk(c, 3.0f);
    const std::span<const float> dData = grid.CreateChunk(d, 4.0f);

    grid.RemoveChunk(b);
    CHECK_FALSE(grid.HasChunk(b));
    CHECK(grid.GetChunkCount() == 3);
    CHECK(ChunkOrder(grid) == std::vector<ChunkCoord>{ a, d, c });
    CHECK(grid.FindChunkIndex(d) == 1);
    CHECK_FALSE(grid.FindChunkIndex(b).has_value());

    // The arrays themselves did not move
    CHECK(grid.FindChunkData(c).data() == cData.data());
    CHECK(grid.FindChunkData(d).data() == dData.data());
    CHECK(dData[0] == 4.0f);

    // Removing the last chunk
    grid.RemoveChunk(c);
    CHECK(ChunkOrder(grid) == std::vector<ChunkCoord>{ a, d });

    // A removed chunk can be created again, at the end
    (void)grid.CreateChunk(b, 5.0f);
    CHECK(ChunkOrder(grid) == std::vector<ChunkCoord>{ a, d, b });
    CHECK(grid.Get(CellCoord{ 8, 0, 0 }) == 5.0f);
}

TEST_CASE("FindNeighbors gives the chunks that share a face", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    const std::vector<ChunkCoord> created{ { 0, 1, 0 }, { -1, 0, 0 }, { 0, 0, 1 }, { 1, 1, 0 }, { 0, 0, -1 } };
    for (const ChunkCoord& chunk : created)
    {
        (void)grid.CreateChunk(chunk, 0.0f);
    }

    // The chunk itself does not exist, and { 1, 1, 0 } shares only an edge with it
    const ChunkNeighbors<ChunkCoord::AxisCount> neighbors = grid.FindNeighbors(ChunkCoord{ 0, 0, 0 });
    CHECK(neighbors.Befores == std::array<std::optional<int32_t>, ChunkCoord::AxisCount>{ 1, std::nullopt, 4 });
    CHECK(neighbors.Nexts == std::array<std::optional<int32_t>, ChunkCoord::AxisCount>{ std::nullopt, 0, 2 });
}

TEST_CASE("ForEachChunkAndNeighbor gives the chunk, then those that share a face", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float, ColumnSpace> grid(ColumnSpace{ 1.0, 3 });
    // { 1, 1 } shares only a corner with { 0, 0 }, and there is no chunk before it along X
    const std::vector<ColumnChunkCoord> created{ { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, -1 }, { 0, 0 } };
    for (const ColumnChunkCoord& chunk : created)
    {
        (void)grid.CreateChunk(chunk, 0.0f);
    }
    std::vector<int32_t> found;
    const auto add = [&found](int32_t index) { found.push_back(index); };

    SECTION("Around a chunk that exists")
    {
        grid.ForEachChunkAndNeighbor(ColumnChunkCoord{ 0, 0 }, add);
        CHECK(found == std::vector<int32_t>{ 4, 3, 2, 0 });
    }
    SECTION("Around a chunk that does not exist")
    {
        grid.ForEachChunkAndNeighbor(ColumnChunkCoord{ -1, 0 }, add);
        CHECK(found == std::vector<int32_t>{ 4 });
    }
}

TEST_CASE("There are no neighbors past the end of the chunk coordinates", "[core][dense-chunked-grid]")
{
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    DenseChunkedGrid<float, ColumnSpace> grid(ColumnSpace{ 1.0, 0 });
    (void)grid.CreateChunk(ColumnChunkCoord{ Lowest, Highest }, 0.0f);
    (void)grid.CreateChunk(ColumnChunkCoord{ Highest, Highest }, 0.0f);
    (void)grid.CreateChunk(ColumnChunkCoord{ Lowest, Lowest }, 0.0f);

    const ChunkNeighbors<ColumnChunkCoord::AxisCount> neighbors = grid.FindNeighbors(ColumnChunkCoord{ Lowest, Highest });
    CHECK(neighbors.Befores == std::array<std::optional<int32_t>, ColumnChunkCoord::AxisCount>{});
    CHECK(neighbors.Nexts == std::array<std::optional<int32_t>, ColumnChunkCoord::AxisCount>{});
}

TEST_CASE("ForEachChunkAround gives the chunks with a cell within the distance", "[core][dense-chunked-grid]")
{
    // All chunks from -3 to 3 along each axis, but one next to the middle
    const ChunkCoord missing{ 1, 0, 0 };
    DenseChunkedGrid<float> grid(WaterSpace);
    for (int32_t z = -3; z <= 3; ++z)
    {
        for (int32_t y = -3; y <= 3; ++y)
        {
            for (int32_t x = -3; x <= 3; ++x)
            {
                if (const ChunkCoord chunk{ x, y, z }; chunk != missing)
                {
                    (void)grid.CreateChunk(chunk, 0.0f);
                }
            }
        }
    }

    // A chunk has 8 cells, so 9 cells reach into the second chunk
    const int32_t distance = GENERATE(0, 1, 8, 9, 16);
    CAPTURE(distance);
    const int32_t reach = distance == 0 ? 0 : distance <= 8 ? 1 : 2;
    // The chunks were created along X first, then Y, then Z, the order they are given in
    std::vector<ChunkCoord> expected;
    for (const ChunkCoord& chunk : ChunkOrder(grid))
    {
        if (std::max({ std::abs(chunk.X), std::abs(chunk.Y), std::abs(chunk.Z) }) <= reach)
        {
            expected.push_back(chunk);
        }
    }
    std::vector<ChunkCoord> found;
    grid.ForEachChunkAround(ChunkCoord{ 0, 0, 0 }, distance, [&](int32_t index) { found.push_back(grid.GetChunkCoord(index)); });
    CHECK(found == expected);
}

TEST_CASE("ForEachChunkAround also works around a chunk that does not exist", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float, ColumnSpace> grid(ColumnSpace{ 1.0, 3 });
    (void)grid.CreateChunk(ColumnChunkCoord{ 1, 1 }, 0.0f);
    (void)grid.CreateChunk(ColumnChunkCoord{ -1, 0 }, 0.0f);
    std::vector<int32_t> found;
    grid.ForEachChunkAround(ColumnChunkCoord{ 0, 0 }, 1, [&](int32_t index) { found.push_back(index); });
    CHECK(found == std::vector<int32_t>{ 1, 0 });
}

TEST_CASE("ForEachChunkAround ends at the ends of the range of chunk coordinates", "[core][dense-chunked-grid]")
{
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    DenseChunkedGrid<float, ColumnSpace> grid(ColumnSpace{ 1.0, 0 });
    (void)grid.CreateChunk(ColumnChunkCoord{ Lowest, Highest }, 0.0f);
    (void)grid.CreateChunk(ColumnChunkCoord{ Highest, Highest }, 0.0f);
    std::vector<int32_t> found;
    grid.ForEachChunkAround(ColumnChunkCoord{ Lowest, Highest }, 2, [&](int32_t index) { found.push_back(index); });
    CHECK(found == std::vector<int32_t>{ 0 });
}

TEST_CASE("The same CreateChunk / RemoveChunk calls give the same order", "[core][dense-chunked-grid]")
{
    const auto build = [] {
        DenseChunkedGrid<float> grid(WaterSpace);
        for (int32_t i = 0; i < 100; ++i)
        {
            (void)grid.CreateChunk(ChunkCoord{ (i * 37) % 11 - 5, i, -i }, 0.0f);
        }
        for (int32_t i = 0; i < 100; i += 3)
        {
            grid.RemoveChunk(ChunkCoord{ (i * 37) % 11 - 5, i, -i });
        }
        return ChunkOrder(grid);
    };

    CHECK(build() == build());
}

TEST_CASE("A grid can be moved, but not copied", "[core][dense-chunked-grid]")
{
    STATIC_CHECK(std::is_nothrow_move_constructible_v<DenseChunkedGrid<float>>);
    STATIC_CHECK(std::is_nothrow_move_assignable_v<DenseChunkedGrid<float>>);
    STATIC_CHECK_FALSE(std::is_copy_constructible_v<DenseChunkedGrid<float>>);
    STATIC_CHECK_FALSE(std::is_copy_assignable_v<DenseChunkedGrid<float>>);

    DenseChunkedGrid<float> source(WaterSpace);
    const std::span<const float> data = source.CreateChunk(ChunkCoord{ 1, 2, 3 }, 9.0f);

    const DenseChunkedGrid<float> moved(std::move(source));
    CHECK(moved.GetChunkCount() == 1);
    CHECK(moved.FindChunkData(ChunkCoord{ 1, 2, 3 }).data() == data.data());
    CHECK(moved.Get(CellCoord{ 8, 16, 24 }) == 9.0f);
}

TEST_CASE("A grid can be stored in a Result", "[core][dense-chunked-grid]")
{
    fudo::core::Result<DenseChunkedGrid<float>> result{ DenseChunkedGrid<float>(WaterSpace) };
    REQUIRE(result.HasValue());
    (void)result.GetValue().CreateChunk(ChunkCoord{ 0, 0, 0 }, 1.0f);
    CHECK(result.GetValue().GetChunkCount() == 1);
}

TEST_CASE("Material ids can be stored", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<std::uint16_t> terrain(GridSpace{ 0.5, 4 });
    (void)terrain.CreateChunk(ChunkCoord{ 0, 0, -1 }, std::uint16_t{ 0 });
    terrain.Set(CellCoord{ 3, 4, -1 }, std::uint16_t{ 42 });

    CHECK(GetCellsPerChunk(terrain.GetSpace()) == 4096);
    CHECK(terrain.Get(CellCoord{ 3, 4, -1 }) == 42);
    CHECK(terrain.Get(CellCoord{ 3, 4, -2 }) == 0);
}

#if FUDO_ENABLE_ASSERTS

TEST_CASE("Misusing chunks is caught by FUDO_ASSERT and changes nothing", "[core][dense-chunked-grid]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    const std::span<const float> data = grid.CreateChunk(ChunkCoord{ 0, 0, 0 }, 1.0f);

    const fudo::tests::ScopedAssertSpy spy;

    SECTION("ForEachChunkAround calls nothing for a negative distance")
    {
        int32_t count = 0;
        grid.ForEachChunkAround(ChunkCoord{ 0, 0, 0 }, -100, [&count](int32_t) { ++count; });
        CHECK(spy.GetFailureCount() == 1);
        CHECK(count == 0);
    }

    SECTION("Creating a chunk twice returns the existing chunk")
    {
        CHECK(grid.CreateChunk(ChunkCoord{ 0, 0, 0 }, 2.0f).data() == data.data());
        CHECK(spy.GetFailureCount() == 1);
        CHECK(data[0] == 1.0f);
        CHECK(grid.GetChunkCount() == 1);
    }

    SECTION("Removing a chunk that does not exist")
    {
        grid.RemoveChunk(ChunkCoord{ 1, 0, 0 });
        CHECK(spy.GetFailureCount() == 1);
        CHECK(grid.GetChunkCount() == 1);
    }

    SECTION("Setting a cell in a chunk that does not exist")
    {
        grid.Set(CellCoord{ -1, 0, 0 }, 3.0f);
        CHECK(spy.GetFailureCount() == 1);
        CHECK(grid.GetChunkCount() == 1);
    }
}

#endif
