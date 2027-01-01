// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <span>
#include <unordered_set>
#include <vector>

#include "fudo/core/space/Coord.h"

namespace fudo::core
{
/**
 * @class UniqueChunkList
 * @brief A list of chunks without repeats, in the order they were first added, e.g. the chunks to calculate again in a step.
 *
 * The order depends only on the calls of Add, not on hash values, so going through the chunks gives the same result everywhere.
 * To keep the changes of a grid for readers that come later, use ChangeTracker.
 *
 * Usage:
 * @code
 * UniqueChunkList<> chunks;
 * chunks.Add(ChunkCoord{ 1, 0, 0 });
 * chunks.Add(ChunkCoord{ 1, 0, 0 });   // Already in the list
 * for (const ChunkCoord& chunk : chunks.GetChunks()) { ... }   // Once
 * chunks.Clear();
 * @endcode
 *
 * @tparam CoordType ChunkCoord, or ColumnChunkCoord for the chunks of a grid of columns.
 */
template <class CoordType = ChunkCoord>
class UniqueChunkList
{
  public:
    UniqueChunkList() = default;

    // Move-only like the grids, with noexcept moves so a class that has a list can be stored in a Result.
    // (Some standard libraries do not mark the move of unordered_set noexcept, because it may allocate.
    // The core is built without exceptions, so an allocation failure stops the program either way.)
    UniqueChunkList(const UniqueChunkList&) = delete;
    UniqueChunkList(UniqueChunkList&&) noexcept = default;
    ~UniqueChunkList() = default;

  public:
    UniqueChunkList& operator=(const UniqueChunkList&) = delete;
    UniqueChunkList& operator=(UniqueChunkList&&) noexcept = default;

  public:
    /** Adds a chunk at the end. Changes nothing if it is already in the list. */
    void Add(const CoordType& chunk)
    {
        if (Known.insert(chunk).second)
        {
            Chunks.push_back(chunk);
        }
    }

    /** Removes every chunk. The memory is kept, so a list that is filled at each step does not allocate it again. */
    void Clear()
    {
        Chunks.clear();
        Known.clear();
    }

    /** @warning Valid only until the list is changed or destroyed. */
    [[nodiscard]] std::span<const CoordType> GetChunks() const { return Chunks; }

  private:
    /** In the order they were first added. */
    std::vector<CoordType> Chunks;

    /** The same chunks, to tell quickly whether one is already in Chunks. */
    std::unordered_set<CoordType, ChunkCoordHash> Known;
};
} // namespace fudo::core
