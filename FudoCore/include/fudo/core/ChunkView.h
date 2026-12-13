// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>

#include "fudo/core/Assert.h"
#include "fudo/core/Coord.h"
#include "fudo/core/GridSpace.h"

// A read-only view of one chunk of a grid: its coordinate and the values of its cells.
// Readers (display, coupling between modules, GPU upload, ...) get chunks as views,
// so they can read a chunk but not change it.
//
// The view does not own the values. It is valid as long as the array it points to,
// e.g. until a chunk of DenseChunkedGrid is removed or the grid is destroyed.
// A view is small and trivially copyable, so it is passed by value.

namespace fudo::core
{
    template <class T>
    class ChunkView
    {
    public:
        using ValueType = T;

        // cells points to the chunk's GetCellsPerChunk(space) values, in the order of LocalToIndex
        ChunkView(const GridSpace& space, const ChunkCoord& coord, const T* cells)
            : Space(space)
            , Coord(coord)
            , Cells(cells)
        {
            FUDO_ASSERT_MSG(cells != nullptr, "a ChunkView needs the chunk's values");
        }

        // GetSpace() and GetCoord() return copies, so a reference bound to the result stays valid
        // even when the view is a temporary (e.g. FindChunkView(c)->GetSpace()). Both types are small.
        [[nodiscard]] GridSpace GetSpace() const { return Space; }

        [[nodiscard]] ChunkCoord GetCoord() const { return Coord; }

        // The number of values that GetData() points to
        [[nodiscard]] int32_t GetCellCount() const { return GetCellsPerChunk(Space); }

        // All values of the chunk (GetCellCount() values, in the order of LocalToIndex), e.g. to copy or upload them at once
        [[nodiscard]] const T* GetData() const { return Cells; }

        // The value of a cell, from its position inside the chunk (as CellToLocal returns it).
        // A position outside the chunk is a bug and is caught by FUDO_ASSERT in LocalToIndex.
        // To read by a cell coordinate of the whole grid, use the grid's Get.
        [[nodiscard]] const T& Get(const CellCoord& local) const { return Cells[LocalToIndex(Space, local)]; }

    private:
        GridSpace  Space;   // A copy, so the view does not depend on where the grid keeps its GridSpace
        ChunkCoord Coord;
        const T*   Cells;
    };
}
