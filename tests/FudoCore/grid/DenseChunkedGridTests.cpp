// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "Fakes/AssertSpy.h"
#include "Support/CoreStringMakers.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/DenseChunkedGrid.h"

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::DenseChunkedGrid;
using fudo::core::GridSpace;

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

// --- Index inside a chunk (GridSpace.h) ---

TEST_CASE("LocalToIndex and IndexToLocal are inverses, with X changing fastest", "[core][grid-space]")
{
    const int32_t shift = GENERATE(0, 1, 3, 4);
    const GridSpace space{ 1.0, shift };
    CAPTURE(shift);

    const int32_t size = fudo::core::GetChunkSizeInCells(space);
    CHECK(fudo::core::GetCellsPerChunk(space) == size * size * size);

    int32_t expected = 0;
    for (int32_t z = 0; z < size; ++z)
    {
        for (int32_t y = 0; y < size; ++y)
        {
            for (int32_t x = 0; x < size; ++x)
            {
                const CellCoord local{ x, y, z };
                REQUIRE(fudo::core::LocalToIndex(space, local) == expected);
                REQUIRE(fudo::core::IndexToLocal(space, expected) == local);
                ++expected;
            }
        }
    }
}

TEST_CASE("GetCellsPerChunk fits the largest ChunkShift", "[core][grid-space]")
{
    const GridSpace space{ 1.0, fudo::core::MaxChunkShift };
    CHECK(fudo::core::GetCellsPerChunk(space) == (int32_t{ 1 } << 30));
    CHECK(fudo::core::LocalToIndex(space, CellCoord{ 1023, 1023, 1023 }) == (int32_t{ 1 } << 30) - 1);
}

// --- DenseChunkedGrid ---

TEST_CASE("A new grid has no chunks", "[core][dense-chunked-grid]")
{
    const DenseChunkedGrid<float> grid(WaterSpace);

    CHECK(grid.GetSpace().CellSize == WaterSpace.CellSize);
    CHECK(grid.GetSpace().ChunkShift == WaterSpace.ChunkShift);
    CHECK(GetCellsPerChunk(grid.GetSpace()) == 512);
    CHECK(grid.GetChunkCount() == 0);
    CHECK_FALSE(grid.HasChunk(ChunkCoord{ 0, 0, 0 }));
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
    for (int32_t z = -1; z <= 0; ++z)
    {
        for (int32_t y = -1; y <= 0; ++y)
        {
            for (int32_t x = -1; x <= 0; ++x)
            {
                (void)grid.CreateChunk(ChunkCoord{ x, y, z }, 0.0f);
            }
        }
    }

    // The 2x2x2 cells around the origin are in 8 different chunks
    std::vector<CellCoord> cells;
    for (int32_t z = -1; z <= 0; ++z)
    {
        for (int32_t y = -1; y <= 0; ++y)
        {
            for (int32_t x = -1; x <= 0; ++x)
            {
                cells.push_back(CellCoord{ x, y, z });
            }
        }
    }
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

    const fudo::test::ScopedAssertSpy spy;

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
