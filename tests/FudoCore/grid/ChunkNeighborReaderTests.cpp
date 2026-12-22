// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <limits>

#include "Support/CoreStringMakers.h"
#include "fudo/core/grid/ChunkNeighborReader.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/FaceStep.h"
#include "fudo/core/space/GridSpace.h"

using fudo::core::AxisX;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ChunkNeighborReader;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnCoord;
using fudo::core::ColumnSpace;
using fudo::core::DenseChunkedGrid;
using fudo::core::FaceStep;
using fudo::core::GridSpace;

namespace
{
/** Checks every cell of a chunk, and its neighbors along every axis, against the grid itself. */
template <class SpaceType>
void CheckMatchesGrid(const DenseChunkedGrid<int32_t, SpaceType>& grid, const typename SpaceType::ChunkCoordType& chunk)
{
    const ChunkNeighborReader<int32_t, SpaceType> reader(grid, chunk);
    const SpaceType space = grid.GetSpace();
    for (int32_t index = 0; index < GetCellsPerChunk(space); ++index)
    {
        const typename SpaceType::CellCoordType local = IndexToLocal(space, index);
        const typename SpaceType::CellCoordType cell = ChunkToCell(space, chunk) + local;
        CAPTURE(cell);
        CHECK(&reader.Get(local) == grid.TryGet(cell));
        for (int32_t axis = 0; axis < SpaceType::CellCoordType::AxisCount; ++axis)
        {
            CAPTURE(axis);
            CHECK(reader.TryGetBefore(local, axis) == grid.TryGet(*TryStep(cell, FaceStep{ axis, -1 })));
            CHECK(reader.TryGetNext(local, axis) == grid.TryGet(*TryStep(cell, FaceStep{ axis, 1 })));
        }
    }
}
} // namespace

TEST_CASE("A ChunkNeighborReader reads a chunk of cells and the cells next to it", "[core][chunk-neighbor-reader]")
{
    DenseChunkedGrid<int32_t> grid(GridSpace{ 1.0, GENERATE(0, 1, 2) });
    CAPTURE(grid.GetSpace().ChunkShift);
    // A chunk with a neighbor on one side of each axis, and none on the other
    const ChunkCoord chunk{ 0, 0, 0 };
    for (const ChunkCoord& existing : { chunk, ChunkCoord{ -1, 0, 0 }, ChunkCoord{ 0, 1, 0 }, ChunkCoord{ 0, 0, -1 } })
    {
        grid.CreateChunk(existing, 0);
    }
    CheckMatchesGrid(grid, chunk);
    CheckMatchesGrid(grid, ChunkCoord{ 0, 1, 0 });
}

TEST_CASE("A ChunkNeighborReader reads a chunk of columns and the columns next to it", "[core][chunk-neighbor-reader]")
{
    DenseChunkedGrid<int32_t, ColumnSpace> grid(ColumnSpace{ 1.0, GENERATE(0, 1, 2) });
    CAPTURE(grid.GetSpace().ChunkShift);
    const ColumnChunkCoord chunk{ 0, 0 };
    for (const ColumnChunkCoord& existing : { chunk, ColumnChunkCoord{ -1, 0 }, ColumnChunkCoord{ 0, 1 } })
    {
        grid.CreateChunk(existing, 0);
    }
    CheckMatchesGrid(grid, chunk);
    CheckMatchesGrid(grid, ColumnChunkCoord{ -1, 0 });
}

TEST_CASE("A ChunkNeighborReader has no neighbors past the ends of the coordinates", "[core][chunk-neighbor-reader]")
{
    // One cell per chunk, so the chunks at the ends exist
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    DenseChunkedGrid<int32_t> grid(GridSpace{ 1.0, 0 });
    grid.CreateChunk(ChunkCoord{ Lowest, 0, 0 }, 1);
    grid.CreateChunk(ChunkCoord{ Highest, 0, 0 }, 2);

    const CellCoord local{ 0, 0, 0 };
    CHECK(ChunkNeighborReader<int32_t>(grid, ChunkCoord{ Lowest, 0, 0 }).TryGetBefore(local, AxisX) == nullptr);
    CHECK(ChunkNeighborReader<int32_t>(grid, ChunkCoord{ Highest, 0, 0 }).TryGetNext(local, AxisX) == nullptr);
}
