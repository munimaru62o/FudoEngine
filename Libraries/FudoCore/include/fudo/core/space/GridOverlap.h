// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>

#include "fudo/core/base/Assert.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridAxis.h"
#include "fudo/core/space/GridSpace.h"

namespace fudo::core
{
// Which parts of two grids cover the same place: a grid of cells and a grid of columns, seen from above,
// or two grids of cells (at the end of this file).
// They are for passing values between two grids, e.g. the shape of the terrain to the water and to the wind.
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
// --- Two grids of cells ---
// The same for two grids of cells of different sizes, e.g. the terrain and the wind.
// The coarse cells must not be smaller than the fine ones (coarseSpace.CellSize >= fineSpace.CellSize),
// so a coarse cell covers whole fine cells.

/** Whether the fine cells that a coarse cell covers have coordinates that fit in int32_t. */
[[nodiscard]] inline bool IsCellInCellRange(const GridSpace& coarseSpace, const CellCoord& cell, const GridSpace& fineSpace)
{
    // False for NaN and infinity too, which the ratio can give for extreme cell sizes
    const double finePerCoarse = coarseSpace.CellSize / fineSpace.CellSize;
    const auto isInRange = [finePerCoarse](int32_t axis) {
        return detail::IsInCellRange(axis * finePerCoarse) && detail::IsInCellRange((axis + 1.0) * finePerCoarse - 1.0);
    };
    return isInRange(cell.X) && isInRange(cell.Y) && isInRange(cell.Z);
}

/**
 * The fine cells that a coarse cell covers. The same cell if both grids have the same CellSize.
 *
 * @warning A cell that fails IsCellInCellRange is a bug and is caught by FUDO_ASSERT.
 */
[[nodiscard]] inline CellBox GetCellsInCell(const GridSpace& coarseSpace, const CellCoord& cell, const GridSpace& fineSpace)
{
    FUDO_ASSERT_MSG(IsCellInCellRange(coarseSpace, cell, fineSpace), "the cell is outside the range of the fine cell coordinates");
    // Exact in double, since the ratio is a power of two
    const double finePerCoarse = coarseSpace.CellSize / fineSpace.CellSize;
    const auto getFirst = [finePerCoarse](int32_t axis) { return static_cast<int32_t>(axis * finePerCoarse); };
    const auto getLast = [finePerCoarse](int32_t axis) { return static_cast<int32_t>((axis + 1.0) * finePerCoarse - 1.0); };
    return CellBox{
        CellCoord{ getFirst(cell.X), getFirst(cell.Y), getFirst(cell.Z) },
        CellCoord{ getLast(cell.X), getLast(cell.Y), getLast(cell.Z) },
    };
}

/** The coarse cells that cover any cell of a fine chunk. One if a coarse cell is larger than the chunk. */
[[nodiscard]] inline CellBox GetCellsOverChunk(const GridSpace& fineSpace, const ChunkCoord& chunk, const GridSpace& coarseSpace)
{
    FUDO_ASSERT_MSG(coarseSpace.CellSize >= fineSpace.CellSize, "the coarse cells must not be smaller than the fine ones");
    // Exact in double, since both sizes are powers of two. Infinite for extreme sizes, which toCoarse handles
    const double finePerCoarse = coarseSpace.CellSize / fineSpace.CellSize;
    const CellCoord firstCell = ChunkToCell(fineSpace, chunk);
    const double lastLocal = GetChunkSizeInCells(fineSpace) - 1.0;
    // The coarse cells are not smaller than the fine ones, so they fit in int32_t like the fine cells
    const auto toCoarse = [finePerCoarse](double cell) {
        // Not a plain floor: with an infinite ratio, a negative cell divided by it is -0.0, but its coarse cell is -1
        return static_cast<int32_t>(detail::WorldAxisToCellUnchecked(cell, finePerCoarse));
    };
    return CellBox{
        CellCoord{ toCoarse(firstCell.X), toCoarse(firstCell.Y), toCoarse(firstCell.Z) },
        CellCoord{ toCoarse(firstCell.X + lastLocal), toCoarse(firstCell.Y + lastLocal), toCoarse(firstCell.Z + lastLocal) },
    };
}
} // namespace fudo::core
