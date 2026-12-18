// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <functional>

#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"

namespace fudo::core
{
/**
 * Splits a box of cells into the parts in each chunk that it touches, e.g. to fill or read the cells of a box chunk by chunk,
 * looking each chunk up once instead of once per cell.
 *
 * Usage:
 * @code
 * ForEachChunkInBox(space, box, [&](const ChunkCoord& chunk, const CellBox& local) {
 *     const std::span<T> cells = grid.FindChunkData(chunk);
 *     // The cells from local.Min to local.Max of the chunk, e.g. at LocalToIndex(space, CellCoord{ x, y, z })
 * });
 * @endcode
 *
 * @param space Must have passed Validate().
 * @param box   Nothing is called for an empty box.
 * @param fn    Called as fn(const ChunkCoord& chunk, const CellBox& local) for each chunk, along X first, then Y, then Z,
 *              with the part of the box in that chunk, in the chunk's own coordinates (from 0 to the chunk size - 1). Never empty.
 */
template <class Fn>
    requires std::invocable<Fn&, const ChunkCoord&, const CellBox&>
void ForEachChunkInBox(const GridSpace& space, const CellBox& box, Fn&& fn)
{
    if (IsEmpty(box))
    {
        return;
    }
    const ChunkCoord firstChunk = CellToChunk(space, box.Min);
    const ChunkCoord lastChunk = CellToChunk(space, box.Max);
    const int64_t lastLocal = GetChunkSizeInCells(space) - 1;
    // int64_t, since the last chunk can be the largest int32_t, and a box can reach far from a chunk
    for (int64_t z = firstChunk.Z; z <= lastChunk.Z; ++z)
    {
        for (int64_t y = firstChunk.Y; y <= lastChunk.Y; ++y)
        {
            for (int64_t x = firstChunk.X; x <= lastChunk.X; ++x)
            {
                const ChunkCoord chunk{ static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(z) };
                const CellCoord origin = ChunkToCell(space, chunk);
                CellBox local{};
                for (int32_t axis = 0; axis < CellCoord::AxisCount; ++axis)
                {
                    local.Min[axis] = static_cast<int32_t>(std::max<int64_t>(int64_t{ box.Min[axis] } - origin[axis], 0));
                    local.Max[axis] = static_cast<int32_t>(std::min<int64_t>(int64_t{ box.Max[axis] } - origin[axis], lastLocal));
                }
                std::invoke(fn, chunk, local);
            }
        }
    }
}
} // namespace fudo::core
