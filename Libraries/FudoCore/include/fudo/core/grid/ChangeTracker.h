// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

#include "fudo/core/base/Assert.h"
#include "fudo/core/space/Coord.h"

namespace fudo::core
{
/**
 * @enum ChunkChangeKind
 * @brief What happened to a chunk.
 */
enum class ChunkChangeKind : uint8_t
{
    /** Created, or its cells changed. */
    Changed,

    /** Removed (e.g. unloaded), so a reader can drop what it built for the chunk. */
    Removed,
};

/**
 * @struct ChunkChange
 * @brief The latest change of one chunk, given by ChangeTracker::ForEachChangedChunk.
 */
struct ChunkChange
{
    ChunkCoord Coord;
    ChunkChangeKind Kind;

    /** The revision at which this change was recorded. */
    uint64_t Revision;
};

/**
 * @struct ChangeReadResult
 * @brief The result of ChangeTracker::ForEachChangedChunk.
 */
struct ChangeReadResult
{
    /** The latest revision. Pass it as `since` next time. */
    uint64_t Revision;

    /**
     * True if changes after `since` were already discarded (see ChangeTracker's constructor).
     * The callback was not called then, and the reader has to rebuild everything from the current state.
     */
    bool NeedsFullRebuild;
};

/**
 * @class ChangeTracker
 * @brief Records which chunks of one grid instance changed, with revision numbers.
 *
 * Each reader (display, coupling between modules, saving, ...) can get only the chunks that changed since it last looked.
 *
 * - The tracker has a revision counter that increases by one with every recorded change.
 * - A reader keeps the revision it last saw, and passes it to ForEachChangedChunk.
 *   The returned revision is what it passes next time.
 * - The tracker does not know its readers, so any number of readers can read at their own timing
 *   (once per frame, once per step, only when saving, ...). Nothing is cleared by reading.
 *
 * The tracker only records what it is told. The code that changes a grid (applying edits, a simulation step)
 * calls MarkChanged / MarkRemoved, because a grid cannot know when its cells were written through a pointer.
 *
 * Usage:
 * @code
 * tracker.MarkChanged(chunk);
 *
 * const ChangeReadResult result = tracker.ForEachChangedChunk(lastSeen, [&](const ChunkChange& change) { ... });
 * if (result.NeedsFullRebuild)
 * {
 *     // The callback was not called. Rebuild everything from the current state of the grid.
 * }
 * lastSeen = result.Revision;
 * @endcode
 *
 * @warning Update lastSeen only after handling NeedsFullRebuild, or the discarded changes are never handled.
 */
class ChangeTracker
{
  public:
    /**
     * The log is compacted when it grows past CompactThresholdFactor * maxTrackedChunks changes.
     *
     * Compacting walks the whole log, and leaves at most maxTrackedChunks changes,
     * so at least maxTrackedChunks changes are recorded between two compactions,
     * and the cost per change stays constant on average (the same idea as std::vector doubling its capacity).
     * A larger factor compacts less often but uses more memory. The headroom also holds repeated changes of the same chunks,
     * which compaction merges without discarding anything.
     */
    static constexpr int32_t CompactThresholdFactor = 2;
    static_assert(CompactThresholdFactor > 1, "With a factor of 1, a log of distinct chunks is compacted at every change");

  public:
    /**
     * @param maxTrackedChunks How many chunks' latest changes are kept at least (more than 0).
     *                         A reader never gets NeedsFullRebuild if at most this many chunks changed since its last read.
     *                         If more chunks changed, it may get NeedsFullRebuild
     *                         (when compaction has discarded changes that the reader has not seen).
     *                         The log uses memory for up to CompactThresholdFactor * maxTrackedChunks changes.
     *                         The value depends on the game (how many chunks can change between reads), so the host gives it.
     */
    explicit ChangeTracker(int32_t maxTrackedChunks)
        : MaxTrackedChunks(maxTrackedChunks)
    {
        FUDO_ASSERT_MSG(maxTrackedChunks > 0, "maxTrackedChunks must be more than 0");
    }

    // Move-only like the grids, with noexcept moves so a tracker can be stored in a Result.
    // (Some standard libraries do not mark unordered_map's move noexcept, because it may allocate.
    // The core is built without exceptions, so an allocation failure stops the program either way.)
    ChangeTracker(const ChangeTracker&) = delete;
    ChangeTracker(ChangeTracker&&) noexcept = default;
    ~ChangeTracker() = default;

  public:
    ChangeTracker& operator=(const ChangeTracker&) = delete;
    ChangeTracker& operator=(ChangeTracker&&) noexcept = default;

  public:
    /**
     * The latest revision. 0 until the first change.
     * A new reader that builds everything from the current state starts with this value.
     */
    [[nodiscard]] uint64_t GetRevision() const { return Revision; }

    /** Records that a chunk was created or its cells changed. */
    void MarkChanged(const ChunkCoord& chunk) { Record(chunk, ChunkChangeKind::Changed); }

    void MarkRemoved(const ChunkCoord& chunk) { Record(chunk, ChunkChangeKind::Removed); }

    /**
     * Gives every chunk that changed after `since` to fn, once per chunk with its latest change,
     * in the order the latest changes were recorded.
     * The order depends only on the sequence of MarkChanged / MarkRemoved calls.
     *
     * A reader that needs to record while it goes through the changes collects them in its own buffer first:
     * @code
     * buffer.clear();
     * const ChangeReadResult result =
     *     tracker.ForEachChangedChunk(lastSeen, [&](const ChunkChange& change) { buffer.push_back(change); });
     * if (result.NeedsFullRebuild)
     * {
     *     // The buffer is empty. Rebuild everything from the current state of the grid.
     * }
     * else
     * {
     *     for (const ChunkChange& change : buffer) { ... }
     * }
     * lastSeen = result.Revision;
     * @endcode
     *
     * @param since The revision the reader last saw (0 = since the start). Must not be newer than GetRevision().
     * @param fn    Called as fn(const ChunkChange&). Not called if the result has NeedsFullRebuild.
     * @warning fn must not call MarkChanged / MarkRemoved on this tracker,
     *          because recording may reallocate or compact the log being read (asserts, and nothing is recorded).
     *          Recording to another tracker is fine, and so is reading this tracker again.
     */
    template <class Fn>
        requires std::invocable<Fn&, const ChunkChange&>
    [[nodiscard]] ChangeReadResult ForEachChangedChunk(uint64_t since, Fn&& fn) const
    {
        FUDO_ASSERT_MSG(since <= Revision, "since is newer than the latest revision");
        if (since < DiscardedRevision)
        {
            return ChangeReadResult{ Revision, true };
        }

        // The log is in revision order, so the first change after `since` is found by binary search
        const auto first =
            std::upper_bound(Log.begin(), Log.end(), since, [](uint64_t value, const ChunkChange& change) { return value < change.Revision; });
        ++ReadDepth;
        for (auto it = first; it != Log.end(); ++it)
        {
            if (IsLatest(*it))
            {
                // Through std::invoke, the same way std::invocable checks fn
                std::invoke(fn, *it);
            }
        }
        --ReadDepth;
        return ChangeReadResult{ Revision, false };
    }

  private:
    void Record(const ChunkCoord& chunk, ChunkChangeKind kind)
    {
        // The change is not recorded, so the read in progress keeps a valid log
        FUDO_ASSERT_MSG(ReadDepth == 0, "Changes must not be recorded from a ForEachChangedChunk callback of the same tracker");
        if (ReadDepth > 0) [[unlikely]]
        {
            return;
        }

        ++Revision;
        LatestRevisions.insert_or_assign(chunk, Revision);
        Log.push_back(ChunkChange{ chunk, kind, Revision });

        // See CompactThresholdFactor for why compaction waits until the log is this long
        if (Log.size() > static_cast<std::size_t>(CompactThresholdFactor) * static_cast<std::size_t>(MaxTrackedChunks))
        {
            Compact();
        }
    }

    /** True if this is the chunk's latest change (older changes of the same chunk are skipped when reading). */
    [[nodiscard]] bool IsLatest(const ChunkChange& change) const
    {
        const auto it = LatestRevisions.find(change.Coord);
        return it != LatestRevisions.end() && it->second == change.Revision;
    }

    void Compact()
    {
        // Drop the changes that a later change of the same chunk replaced. The order is kept.
        std::erase_if(Log, [this](const ChunkChange& change) { return !IsLatest(change); });

        // If more chunks than MaxTrackedChunks remain, discard the oldest ones.
        // A reader that has not seen them yet is told to rebuild everything.
        const std::size_t maxTracked = static_cast<std::size_t>(MaxTrackedChunks);
        if (Log.size() > maxTracked)
        {
            const std::size_t discardCount = Log.size() - maxTracked;
            for (std::size_t i = 0; i < discardCount; ++i)
            {
                LatestRevisions.erase(Log[i].Coord);
            }
            DiscardedRevision = Log[discardCount - 1].Revision;
            Log.erase(Log.begin(), Log.begin() + static_cast<std::ptrdiff_t>(discardCount));
        }
    }

  private:
    int32_t MaxTrackedChunks;
    uint64_t Revision = 0;

    /** Changes up to this revision may have been discarded. */
    uint64_t DiscardedRevision = 0;

    /**
     * How many ForEachChangedChunk calls are running (a counter, so a callback can read this tracker again).
     * Mutable because reading is const. Kept in every build, so the class layout does not depend on FUDO_ENABLE_ASSERTS.
     */
    mutable int32_t ReadDepth = 0;

    /** The recorded changes, in revision order. */
    std::vector<ChunkChange> Log;

    /** Each chunk's latest revision in Log. */
    std::unordered_map<ChunkCoord, uint64_t, ChunkCoordHash> LatestRevisions;
};
} // namespace fudo::core
