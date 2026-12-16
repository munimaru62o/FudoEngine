// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>

#include "fudo/core/Assert.h"
#include "fudo/core/ColumnSpace.h"
#include "fudo/core/Coord.h"
#include "fudo/core/GridAxis.h"
#include "fudo/core/GridSpace.h"

namespace fudo::core
{
// Which parts of a grid of cells and a grid of columns cover the same place, seen from above.
// They are for passing values between two grids, e.g. the shape of the terrain to the water.
//
// The columns must not be smaller than the cells (columnSpace.CellSize >= gridSpace.CellSize).
// Both sizes are powers of two and the grids share their origin, so a column then covers whole cells.
// Both spaces must have passed Validate().

/**
 * @struct ColumnBox
 * @brief A rectangle of columns from Min to Max, with both ends included.
 */
struct ColumnBox
{
    ColumnCoord Min;
    ColumnCoord Max;
};

/**
 * @struct ColumnChunkBox
 * @brief A rectangle of chunks of columns from Min to Max, with both ends included.
 */
struct ColumnChunkBox
{
    ColumnChunkCoord Min;
    ColumnChunkCoord Max;
};

/** Whether the cells that a column covers have coordinates that fit in int32_t. */
[[nodiscard]] inline bool IsColumnInCellRange(const ColumnSpace& columnSpace, const ColumnCoord& column, const GridSpace& gridSpace)
{
    // False for NaN and infinity too, which the ratio can give for extreme cell sizes
    const double cellsPerColumn = columnSpace.CellSize / gridSpace.CellSize;
    const auto isInRange = [cellsPerColumn](int32_t axis) {
        return detail::IsInCellRange(axis * cellsPerColumn) && detail::IsInCellRange((axis + 1.0) * cellsPerColumn - 1.0);
    };
    return isInRange(column.X) && isInRange(column.Y);
}

/**
 * The X and Y of the cells that a column covers. The same as the column if both grids have the same CellSize.
 *
 * @warning A column that fails IsColumnInCellRange is a bug and is caught by FUDO_ASSERT.
 */
[[nodiscard]] inline ColumnBox GetCellsInColumn(const ColumnSpace& columnSpace, const ColumnCoord& column, const GridSpace& gridSpace)
{
    FUDO_ASSERT_MSG(IsColumnInCellRange(columnSpace, column, gridSpace), "the column is outside the range of cell coordinates");
    // Exact in double, since the ratio is a power of two
    const double cellsPerColumn = columnSpace.CellSize / gridSpace.CellSize;
    const auto getFirst = [cellsPerColumn](int32_t axis) { return static_cast<int32_t>(axis * cellsPerColumn); };
    const auto getLast = [cellsPerColumn](int32_t axis) { return static_cast<int32_t>((axis + 1.0) * cellsPerColumn - 1.0); };
    return ColumnBox{
        ColumnCoord{ getFirst(column.X), getFirst(column.Y) },
        ColumnCoord{ getLast(column.X), getLast(column.Y) },
    };
}

/**
 * The chunks of columns that cover any cell of a chunk, seen from above.
 * Several if the chunk of cells is larger than a chunk of columns.
 */
[[nodiscard]] inline ColumnChunkBox GetColumnChunksOver(const GridSpace& gridSpace, const ChunkCoord& chunk, const ColumnSpace& columnSpace)
{
    FUDO_ASSERT_MSG(columnSpace.CellSize >= gridSpace.CellSize, "the columns must not be smaller than the cells");
    // Exact in double, since every size is a power of two. Infinite for extreme sizes, which toChunk handles
    const double cellsPerColumnChunk = columnSpace.CellSize / gridSpace.CellSize * GetChunkSizeInCells(columnSpace);
    const CellCoord firstCell = ChunkToCell(gridSpace, chunk);
    const double lastLocal = GetChunkSizeInCells(gridSpace) - 1.0;
    // The columns are not smaller than the cells, so their chunks fit in int32_t like the cells
    const auto toChunk = [cellsPerColumnChunk](double cell) {
        // Not a plain floor: with an infinite size, a negative cell divided by it is -0.0, but its chunk is -1
        return static_cast<int32_t>(detail::WorldAxisToCellUnchecked(cell, cellsPerColumnChunk));
    };
    return ColumnChunkBox{
        ColumnChunkCoord{ toChunk(firstCell.X), toChunk(firstCell.Y) },
        ColumnChunkCoord{ toChunk(firstCell.X + lastLocal), toChunk(firstCell.Y + lastLocal) },
    };
}
} // namespace fudo::core
