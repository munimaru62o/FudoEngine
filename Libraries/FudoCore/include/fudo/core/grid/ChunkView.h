// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "fudo/core/base/Assert.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"

namespace fudo::core
{
/**
 * @class ChunkView
 * @brief A read-only view of one chunk of a grid: its coordinate and the values of its cells.
 *
 * Readers (display, coupling between modules, GPU upload, ...) get chunks as views,
 * so they can read a chunk but not change it.
 * A view is small and trivially copyable, so it is passed by value.
 *
 * Usage:
 * @code
 * if (const std::optional<ChunkView<float>> view = grid.FindChunkView(chunk))
 * {
 *     const float value = view->Get(CellToLocal(view->GetSpace(), cell));   // By a position inside the chunk
 *     const float first = view->GetAt(0);                                     // By an index of the chunk's array
 * }
 * @endcode
 *
 * @tparam T         The value type of the cells.
 * @tparam SpaceType The space of the grid: GridSpace, or ColumnSpace for a grid of columns.
 * @warning The view does not own the values. It is valid only as long as the array it points to,
 *          e.g. until a chunk of DenseChunkedGrid is removed or the grid is destroyed.
 */
template <class T, class SpaceType = GridSpace>
class ChunkView
{
  public:
    using ValueType = T;
    using CellCoordType = typename SpaceType::CellCoordType;
    using ChunkCoordType = typename SpaceType::ChunkCoordType;

  public:
    /** @param cells The chunk's values, in the order of LocalToIndex. There must be GetCellsPerChunk(space) of them. */
    ChunkView(const SpaceType& space, const ChunkCoordType& coord, std::span<const T> cells)
        : Space(space)
        , Coord(coord)
        , Cells(cells)
    {
        FUDO_ASSERT_MSG(cells.size() == static_cast<std::size_t>(GetCellsPerChunk(space)), "a ChunkView needs one value for each cell of the chunk");
    }

  public:
    // GetSpace() and GetCoord() return copies, so a reference bound to the result stays valid
    // even when the view is a temporary (e.g. FindChunkView(c)->GetSpace()). Both types are small.

    [[nodiscard]] SpaceType GetSpace() const { return Space; }

    [[nodiscard]] ChunkCoordType GetCoord() const { return Coord; }

    [[nodiscard]] int32_t GetCellCount() const { return GetCellsPerChunk(Space); }

    /** All values of the chunk (in the order of LocalToIndex), e.g. to copy or upload them at once. */
    [[nodiscard]] std::span<const T> GetData() const { return Cells; }

    /**
     * The value of a cell, from its position inside the chunk (as CellToLocal returns it).
     * To read by a cell coordinate of the whole grid, use the grid's Get.
     *
     * @warning A position outside the chunk is a bug and is caught by FUDO_ASSERT in LocalToIndex.
     */
    [[nodiscard]] const T& Get(const CellCoordType& local) const { return GetAt(LocalToIndex(Space, local)); }

    /**
     * The value at an index of the chunk's array (in the order of LocalToIndex), e.g. to visit every cell in order.
     * IndexToLocal gives the cell's position inside the chunk.
     *
     * @warning An index outside [0, GetCellCount()) is a bug and is caught by FUDO_ASSERT.
     */
    [[nodiscard]] const T& GetAt(int32_t index) const
    {
        FUDO_ASSERT_MSG(index >= 0 && index < GetCellCount(), "the index is outside the chunk");
        // Through data(), since a standard library may check the index of a span itself and stop the program,
        // even when the host's assert handler continues
        return Cells.data()[index];
    }

  private:
    /** A copy, so the view does not depend on where the grid keeps its space. */
    SpaceType Space;

    ChunkCoordType Coord;
    std::span<const T> Cells;
};
} // namespace fudo::core
