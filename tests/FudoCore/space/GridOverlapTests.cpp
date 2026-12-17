// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>

#include "Support/CoreStringMakers.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridOverlap.h"
#include "fudo/core/space/GridSpace.h"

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
