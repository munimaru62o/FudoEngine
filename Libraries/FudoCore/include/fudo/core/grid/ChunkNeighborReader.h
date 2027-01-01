// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "fudo/core/base/Assert.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/GridSpace.h"

namespace fudo::core
{
/**
 * @class ChunkNeighborReader
 * @brief Reads the values of one chunk of a grid, and of the cells right next to it in the neighboring chunks.
 *
 * For the inner loops of a simulation that read the neighbors of every cell:
 * the neighboring chunks are looked up once, and not for every cell at the edge.
 *
 * Usage:
 * @code
 * const ChunkNeighborReader<float> heats(grid, chunk);
 * ForEachCellInChunk(grid.GetSpace(), [&](std::size_t index, const CellCoord& local) {
 *     const float heat = heats.Get(local);
 *     if (const float* next = heats.TryGetNext(local, AxisX); next != nullptr) { ... }   // The cell toward +X
 * });
 * @endcode
 *
 * For a loop that the compiler can turn into SIMD instructions, CopyNexts and CopyBefores give the neighbors of all cells at once,
 * in the same order as the values of the chunk. The water calculates its top layer with them.
 *
 * @tparam T         The value of a cell.
 * @tparam SpaceType GridSpace for a grid of cells, or ColumnSpace for a grid with one value per column (which has no AxisZ).
 * @warning Points into the grid, like a ChunkView. It must not be used after a chunk of the grid is created or removed.
 */
template <class T, class SpaceType = GridSpace>
class ChunkNeighborReader
{
  public:
    using GridType = DenseChunkedGrid<T, SpaceType>;
    using CellCoordType = typename SpaceType::CellCoordType;
    using ChunkCoordType = typename SpaceType::ChunkCoordType;

  private:
    static constexpr int32_t AxisCount = CellCoordType::AxisCount;

  public:
    /** The chunk may not exist: then Get must not be called, but its neighbors can still be read. */
    ChunkNeighborReader(const GridType& grid, const ChunkCoordType& chunk)
        : Space(grid.GetSpace())
        , LastLocal(GetChunkSizeInCells(Space) - 1)
        , Center(grid.FindChunkData(chunk))
    {
        const ChunkNeighbors<AxisCount> neighbors = grid.FindNeighbors(chunk);
        for (int32_t axis = 0; axis < AxisCount; ++axis)
        {
            Befores[axis] = GetValues(grid, neighbors.Befores[axis]);
            Nexts[axis] = GetValues(grid, neighbors.Nexts[axis]);
        }
    }

  public:
    /** The value of a cell of the chunk, from its position in the chunk. */
    [[nodiscard]] const T& Get(const CellCoordType& local) const { return Center[ToIndex(local)]; }

    // The value of the cell next to a cell of the chunk along an axis (toward - or +), or nullptr if there is no chunk there.
    //
    // Both are called for every cell of a simulation, so how they are written matters. Measured with MSVC:
    // - Moving a copy of local and calling LocalToIndex again made a step of the water about 3 times slower.
    // - Returning a std::optional<T> made it about 2.5 times slower.
    // In both, a struct of 8 bytes is written in parts and then read as a whole, and the CPU has to wait for such a read.

    [[nodiscard]] const T* TryGetBefore(const CellCoordType& local, int32_t axis) const
    {
        const std::size_t index = ToIndex(local);
        const std::size_t stride = static_cast<std::size_t>(GetIndexStride(Space, axis));
        // The cell before the first one is the last one along the axis in the chunk before
        return local[axis] > 0 ? At(Center, index - stride) : At(Befores[axis], index + static_cast<std::size_t>(LastLocal) * stride);
    }

    [[nodiscard]] const T* TryGetNext(const CellCoordType& local, int32_t axis) const
    {
        const std::size_t index = ToIndex(local);
        const std::size_t stride = static_cast<std::size_t>(GetIndexStride(Space, axis));
        // The cell after the last one is the first one along the axis in the next chunk
        return local[axis] < LastLocal ? At(Center, index + stride) : At(Nexts[axis], index - static_cast<std::size_t>(LastLocal) * stride);
    }

    // Writes the values that TryGetNext or TryGetBefore gives for every cell of the chunk, in the order of LocalToIndex.
    // Where there is no chunk, neighbors keeps what it had. The chunk itself must exist, and neighbors must have one value for each of its cells

    void CopyNexts(int32_t axis, std::span<T> neighbors) const
    {
        FUDO_ASSERT_MSG(neighbors.size() == Center.size(), "one value is needed for each cell of an existing chunk");
        const std::size_t stride = static_cast<std::size_t>(GetIndexStride(Space, axis));
        const std::size_t inside = static_cast<std::size_t>(LastLocal) * stride;
        // Each line has all cells along the axis. Lines of cells next to each other along the axes before it are copied together
        for (std::size_t first = 0; first < Center.size(); first += inside + stride)
        {
            std::ranges::copy(Center.subspan(first + stride, inside), neighbors.begin() + static_cast<std::ptrdiff_t>(first));
            if (!Nexts[axis].empty())
            {
                std::ranges::copy(Nexts[axis].subspan(first, stride), neighbors.begin() + static_cast<std::ptrdiff_t>(first + inside));
            }
        }
    }

    void CopyBefores(int32_t axis, std::span<T> neighbors) const
    {
        FUDO_ASSERT_MSG(neighbors.size() == Center.size(), "one value is needed for each cell of an existing chunk");
        const std::size_t stride = static_cast<std::size_t>(GetIndexStride(Space, axis));
        const std::size_t inside = static_cast<std::size_t>(LastLocal) * stride;
        for (std::size_t first = 0; first < Center.size(); first += inside + stride)
        {
            std::ranges::copy(Center.subspan(first, inside), neighbors.begin() + static_cast<std::ptrdiff_t>(first + stride));
            if (!Befores[axis].empty())
            {
                std::ranges::copy(Befores[axis].subspan(first + inside, stride), neighbors.begin() + static_cast<std::ptrdiff_t>(first));
            }
        }
    }

  private:
    /** The values of the chunk with an index, or an empty span without one. */
    [[nodiscard]] static std::span<const T> GetValues(const GridType& grid, const std::optional<int32_t>& index)
    {
        return index.has_value() ? grid.GetChunkData(*index) : std::span<const T>{};
    }

    [[nodiscard]] std::size_t ToIndex(const CellCoordType& local) const { return static_cast<std::size_t>(LocalToIndex(Space, local)); }

    /** The value at an index of a chunk, or nullptr if the chunk does not exist. */
    [[nodiscard]] static const T* At(std::span<const T> chunk, std::size_t index) { return !chunk.empty() ? &chunk[index] : nullptr; }

  private:
    SpaceType Space;

    /** The largest position inside a chunk along each axis. */
    int32_t LastLocal;

    // The values of each chunk, in the order of LocalToIndex. Empty if the chunk does not exist.

    std::span<const T> Center;
    std::array<std::span<const T>, AxisCount> Befores;
    std::array<std::span<const T>, AxisCount> Nexts;
};
} // namespace fudo::core
