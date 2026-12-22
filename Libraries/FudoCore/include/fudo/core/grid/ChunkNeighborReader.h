// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/FaceStep.h"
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
 *     if (const float* next = heats.TryGetNext(local, 0); next != nullptr) { ... }   // The cell toward +X
 * });
 * @endcode
 *
 * @tparam T         The value of a cell.
 * @tparam SpaceType GridSpace for a grid of cells, or ColumnSpace for a grid with one value per column (its axes are only 0 and 1).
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
        for (int32_t axis = 0; axis < AxisCount; ++axis)
        {
            Befores[axis] = FindChunk(grid, TryStep(chunk, FaceStep{ axis, -1 }));
            Nexts[axis] = FindChunk(grid, TryStep(chunk, FaceStep{ axis, 1 }));
        }
    }

  public:
    /** The value of a cell of the chunk, from its position in the chunk. */
    [[nodiscard]] const T& Get(const CellCoordType& local) const { return Center[ToIndex(local)]; }

    // The value of the cell next to a cell of the chunk along an axis (toward - or +), or nullptr if there is no chunk there.
    //
    // Both are called for every cell of a simulation, so how they are written matters. Measured with MSVC:
    // - Moving a copy of local and calling LocalToIndex again made a step of the water over 3 times slower.
    // - Returning a std::optional<T> made it about 3 times slower too.
    // - Calculating the index in int32_t instead of std::size_t made it about 10% slower.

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

  private:
    /** The values of a chunk, or an empty span if it does not exist or chunk is not set. */
    [[nodiscard]] static std::span<const T> FindChunk(const GridType& grid, const std::optional<ChunkCoordType>& chunk)
    {
        return chunk.has_value() ? grid.FindChunkData(*chunk) : std::span<const T>{};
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
