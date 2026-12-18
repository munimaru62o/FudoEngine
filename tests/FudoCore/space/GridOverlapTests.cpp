// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>

#include "Support/CoreStringMakers.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridOverlap.h"
#include "fudo/core/space/GridSpace.h"

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ColumnBox;
using fudo::core::ColumnChunkBox;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnCoord;
using fudo::core::ColumnSpace;
using fudo::core::GridSpace;

namespace
{
constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
} // namespace

TEST_CASE("GetCellsInColumn gives the cells that a column covers", "[core][grid-overlap]")
{
    const GridSpace cells{ 0.5, 4 };

    SECTION("The same size")
    {
        const ColumnBox box = GetCellsInColumn(ColumnSpace{ 0.5, 4 }, ColumnCoord{ -3, 7 }, cells);
        CHECK(box.Min == ColumnCoord{ -3, 7 });
        CHECK(box.Max == ColumnCoord{ -3, 7 });
    }
    SECTION("Columns of 4 cells")
    {
        const ColumnBox box = GetCellsInColumn(ColumnSpace{ 2.0, 4 }, ColumnCoord{ -1, 2 }, cells);
        CHECK(box.Min == ColumnCoord{ -4, 8 });
        CHECK(box.Max == ColumnCoord{ -1, 11 });
    }
}

TEST_CASE("IsColumnInCellRange tells whether every cell of a column exists", "[core][grid-overlap]")
{
    const GridSpace cells{ 0.5, 4 };
    const ColumnSpace same{ 0.5, 4 };
    CHECK(IsColumnInCellRange(same, ColumnCoord{ Lowest, Highest }, cells));

    // Columns of 2 cells reach twice as far as the cells
    const ColumnSpace coarse{ 1.0, 4 };
    CHECK(IsColumnInCellRange(coarse, ColumnCoord{ Lowest / 2, Highest / 2 }, cells));
    CHECK_FALSE(IsColumnInCellRange(coarse, ColumnCoord{ Lowest / 2 - 1, 0 }, cells));
    CHECK_FALSE(IsColumnInCellRange(coarse, ColumnCoord{ 0, Highest / 2 + 1 }, cells));
    const ColumnBox last = GetCellsInColumn(coarse, ColumnCoord{ Lowest / 2, Highest / 2 }, cells);
    CHECK(last.Min == ColumnCoord{ Lowest, Highest - 1 });
    CHECK(last.Max == ColumnCoord{ Lowest + 1, Highest });

    // A ratio that is infinite in double
    CHECK_FALSE(IsColumnInCellRange(ColumnSpace{ 0x1p992, 0 }, ColumnCoord{ 0, 0 }, GridSpace{ 0x1p-1000, 0 }));
}

TEST_CASE("GetColumnChunksOver gives the chunks over the cells of a chunk, for any sizes", "[core][grid-overlap]")
{
    const int32_t cellChunkShift = GENERATE(0, 2, 5);
    const int32_t columnChunkShift = GENERATE(0, 2, 5);
    const double columnSize = GENERATE(0.5, 1.0, 4.0);
    const GridSpace cells{ 0.5, cellChunkShift };
    const ColumnSpace columns{ columnSize, columnChunkShift };
    CAPTURE(cellChunkShift, columnChunkShift, columnSize);

    for (int32_t i = -5; i <= 5; ++i)
    {
        const ChunkCoord chunk{ i, 2 * i + 1, 3 };
        const ColumnChunkBox box = GetColumnChunksOver(cells, chunk, columns);

        // The slow and simple way: find the chunk over each cell from its position
        const auto getChunkOver = [&](const CellCoord& local) {
            return CellToChunk(columns, WorldToCell(columns, CellToWorldCenter(cells, ChunkToCell(cells, chunk) + local)));
        };
        ColumnChunkCoord min = getChunkOver(CellCoord{ 0, 0, 0 });
        ColumnChunkCoord max = min;
        for (int32_t a = 0; a < GetChunkSizeInCells(cells); ++a)
        {
            const ColumnChunkCoord over = getChunkOver(CellCoord{ a, a, 0 });
            min = ColumnChunkCoord{ std::min(min.X, over.X), std::min(min.Y, over.Y) };
            max = ColumnChunkCoord{ std::max(max.X, over.X), std::max(max.Y, over.Y) };
        }
        CHECK(box.Min == min);
        CHECK(box.Max == max);
    }
}

TEST_CASE("GetColumnChunksOver works at the smallest and largest cell coordinates", "[core][grid-overlap]")
{
    const GridSpace cells{ 0.5, 4 };
    const ColumnSpace columns{ 0.5, 0 };
    const ColumnChunkBox box = GetColumnChunksOver(cells, ChunkCoord{ Lowest >> 4, Highest >> 4, 0 }, columns);
    CHECK(box.Min == ColumnChunkCoord{ Lowest, Highest - 15 });
    CHECK(box.Max == ColumnChunkCoord{ Lowest + 15, Highest });
}

TEST_CASE("GetColumnChunksOver works for sizes whose ratio is infinite in double", "[core][grid-overlap]")
{
    const GridSpace cells{ 0x1p-1000, 0 };
    const ColumnSpace columns{ 0x1p992, 0 };
    REQUIRE(Validate(cells).IsSuccess());
    REQUIRE(Validate(columns).IsSuccess());

    // Every cell below 0 is in the chunk before 0, however small it is
    const ColumnChunkBox box = GetColumnChunksOver(cells, ChunkCoord{ -5, 5, 0 }, columns);
    CHECK(box.Min == ColumnChunkCoord{ -1, 0 });
    CHECK(box.Max == ColumnChunkCoord{ -1, 0 });
}

TEST_CASE("GetCellsInCell gives the fine cells that a coarse cell covers", "[core][grid-overlap]")
{
    const GridSpace fine{ 0.5, 4 };

    SECTION("The same size")
    {
        const CellBox box = GetCellsInCell(GridSpace{ 0.5, 2 }, CellCoord{ -3, 7, 0 }, fine);
        CHECK(box.Min == CellCoord{ -3, 7, 0 });
        CHECK(box.Max == CellCoord{ -3, 7, 0 });
    }
    SECTION("Coarse cells of 4 fine cells")
    {
        const CellBox box = GetCellsInCell(GridSpace{ 2.0, 2 }, CellCoord{ -1, 2, 0 }, fine);
        CHECK(box.Min == CellCoord{ -4, 8, 0 });
        CHECK(box.Max == CellCoord{ -1, 11, 3 });
    }
}

TEST_CASE("IsCellInCellRange tells whether every fine cell of a coarse cell exists", "[core][grid-overlap]")
{
    const GridSpace fine{ 0.5, 4 };
    CHECK(IsCellInCellRange(GridSpace{ 0.5, 4 }, CellCoord{ Lowest, Highest, Lowest }, fine));

    // Coarse cells of 2 fine cells reach twice as far as the fine cells
    const GridSpace coarse{ 1.0, 4 };
    CHECK(IsCellInCellRange(coarse, CellCoord{ Lowest / 2, Highest / 2, Lowest / 2 }, fine));
    CHECK_FALSE(IsCellInCellRange(coarse, CellCoord{ Lowest / 2 - 1, 0, 0 }, fine));
    CHECK_FALSE(IsCellInCellRange(coarse, CellCoord{ 0, Highest / 2 + 1, 0 }, fine));
    CHECK_FALSE(IsCellInCellRange(coarse, CellCoord{ 0, 0, Highest / 2 + 1 }, fine));
    const CellBox last = GetCellsInCell(coarse, CellCoord{ Lowest / 2, Highest / 2, Highest / 2 }, fine);
    CHECK(last.Min == CellCoord{ Lowest, Highest - 1, Highest - 1 });
    CHECK(last.Max == CellCoord{ Lowest + 1, Highest, Highest });

    // A ratio that is infinite in double
    CHECK_FALSE(IsCellInCellRange(GridSpace{ 0x1p992, 0 }, CellCoord{ 0, 0, 0 }, GridSpace{ 0x1p-1000, 0 }));
}

TEST_CASE("GetCellsOverChunk gives the coarse cells over the fine cells of a chunk, for any sizes", "[core][grid-overlap]")
{
    const int32_t fineChunkShift = GENERATE(0, 2, 5);
    const double coarseSize = GENERATE(0.5, 1.0, 4.0, 64.0);
    const GridSpace fine{ 0.5, fineChunkShift };
    const GridSpace coarse{ coarseSize, 2 };
    CAPTURE(fineChunkShift, coarseSize);

    for (int32_t i = -5; i <= 5; ++i)
    {
        const ChunkCoord chunk{ i, 2 * i + 1, -i };
        const CellBox box = GetCellsOverChunk(fine, chunk, coarse);

        // The slow and simple way: find the coarse cell over each fine cell from its position
        const auto getCellOver = [&](const CellCoord& local) {
            return WorldToCell(coarse, CellToWorldCenter(fine, ChunkToCell(fine, chunk) + local));
        };
        const int32_t last = GetChunkSizeInCells(fine) - 1;
        CHECK(box.Min == getCellOver(CellCoord{ 0, 0, 0 }));
        CHECK(box.Max == getCellOver(CellCoord{ last, last, last }));
    }
}

TEST_CASE("GetCellsOverChunk works at the smallest and largest cell coordinates", "[core][grid-overlap]")
{
    const GridSpace fine{ 0.5, 4 };
    const CellBox box = GetCellsOverChunk(fine, ChunkCoord{ Lowest >> 4, Highest >> 4, Lowest >> 4 }, GridSpace{ 0.5, 0 });
    CHECK(box.Min == CellCoord{ Lowest, Highest - 15, Lowest });
    CHECK(box.Max == CellCoord{ Lowest + 15, Highest, Lowest + 15 });
}

TEST_CASE("GetCellsOverChunk works for sizes whose ratio is infinite in double", "[core][grid-overlap]")
{
    const GridSpace fine{ 0x1p-1000, 0 };
    const GridSpace coarse{ 0x1p992, 0 };
    REQUIRE(Validate(fine).IsSuccess());
    REQUIRE(Validate(coarse).IsSuccess());

    // Every fine cell below 0 is in the coarse cell before 0, however small it is
    const CellBox box = GetCellsOverChunk(fine, ChunkCoord{ -5, 5, 0 }, coarse);
    CHECK(box.Min == CellCoord{ -1, 0, 0 });
    CHECK(box.Max == CellCoord{ -1, 0, 0 });
}
