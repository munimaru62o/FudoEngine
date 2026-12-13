// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

#include "Fakes/AssertSpy.h"
#include "Support/CoreStringMakers.h"
#include "fudo/core/ChangeTracker.h"
#include "fudo/core/Result.h"

using fudo::core::ChangeReadResult;
using fudo::core::ChangeTracker;
using fudo::core::ChunkChange;
using fudo::core::ChunkChangeKind;
using fudo::core::ChunkCoord;

namespace
{
    // A reader that keeps the revision it last saw, like the display or a coupling rule would
    struct Reader
    {
        uint64_t LastSeen = 0;
        bool NeededFullRebuild = false;
        std::vector<ChunkChange> Changes;

        void Read(const ChangeTracker& tracker)
        {
            Changes.clear();
            const ChangeReadResult result =
                tracker.ForEachChangedChunk(LastSeen, [this](const ChunkChange& change) { Changes.push_back(change); });
            LastSeen = result.Revision;
            NeededFullRebuild = result.NeedsFullRebuild;
        }

        std::vector<ChunkCoord> Coords() const
        {
            std::vector<ChunkCoord> coords;
            for (const ChunkChange& change : Changes)
            {
                coords.push_back(change.Coord);
            }
            return coords;
        }
    };

    constexpr ChunkCoord A{ 0, 0, 0 };
    constexpr ChunkCoord B{ 1, 0, 0 };
    constexpr ChunkCoord C{ -1, 2, 3 };
    constexpr ChunkCoord D{ 0, -5, 0 };
}

TEST_CASE("A new tracker has no changes", "[core][change-tracker]")
{
    const ChangeTracker tracker(16);
    CHECK(tracker.GetRevision() == 0);

    Reader reader;
    reader.Read(tracker);
    CHECK(reader.Changes.empty());
    CHECK_FALSE(reader.NeededFullRebuild);
    CHECK(reader.LastSeen == 0);
}

TEST_CASE("Each change increases the revision by one", "[core][change-tracker]")
{
    ChangeTracker tracker(16);
    tracker.MarkChanged(A);
    CHECK(tracker.GetRevision() == 1);
    tracker.MarkChanged(A);
    tracker.MarkRemoved(B);
    CHECK(tracker.GetRevision() == 3);
}

TEST_CASE("A reader gets the chunks changed since it last looked, in the order they changed", "[core][change-tracker]")
{
    ChangeTracker tracker(16);
    Reader reader;

    tracker.MarkChanged(B);
    tracker.MarkChanged(A);
    reader.Read(tracker);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ B, A });
    CHECK(reader.LastSeen == 2);

    // Nothing new
    reader.Read(tracker);
    CHECK(reader.Changes.empty());

    tracker.MarkChanged(C);
    reader.Read(tracker);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ C });
    CHECK(reader.Changes[0].Revision == 3);
}

TEST_CASE("A chunk changed many times is reported once, at its latest change", "[core][change-tracker]")
{
    ChangeTracker tracker(16);
    tracker.MarkChanged(A);
    tracker.MarkChanged(B);
    tracker.MarkChanged(A);
    tracker.MarkChanged(A);

    Reader reader;
    reader.Read(tracker);
    REQUIRE(reader.Coords() == std::vector<ChunkCoord>{ B, A });
    CHECK(reader.Changes[1].Revision == 4);
}

TEST_CASE("Removals are reported with their kind, and the latest kind wins", "[core][change-tracker]")
{
    ChangeTracker tracker(16);
    tracker.MarkChanged(A);
    tracker.MarkChanged(B);
    tracker.MarkRemoved(A);
    tracker.MarkRemoved(B);
    tracker.MarkChanged(B);   // Created again

    Reader reader;
    reader.Read(tracker);
    REQUIRE(reader.Changes.size() == 2);
    CHECK(reader.Changes[0].Coord == A);
    CHECK(reader.Changes[0].Kind == ChunkChangeKind::Removed);
    CHECK(reader.Changes[1].Coord == B);
    CHECK(reader.Changes[1].Kind == ChunkChangeKind::Changed);
}

TEST_CASE("Readers at different timings do not affect each other", "[core][change-tracker]")
{
    ChangeTracker tracker(16);
    Reader everyStep;
    Reader sometimes;

    tracker.MarkChanged(A);
    everyStep.Read(tracker);
    CHECK(everyStep.Coords() == std::vector<ChunkCoord>{ A });

    tracker.MarkChanged(B);
    everyStep.Read(tracker);
    CHECK(everyStep.Coords() == std::vector<ChunkCoord>{ B });

    // The other reader still gets everything since it last looked
    sometimes.Read(tracker);
    CHECK(sometimes.Coords() == std::vector<ChunkCoord>{ A, B });
}

TEST_CASE("A reader starting from GetRevision gets only later changes", "[core][change-tracker]")
{
    ChangeTracker tracker(16);
    tracker.MarkChanged(A);
    tracker.MarkChanged(B);

    Reader reader;
    reader.LastSeen = tracker.GetRevision();   // Built everything from the current state
    tracker.MarkChanged(C);
    reader.Read(tracker);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ C });
}

TEST_CASE("Repeated changes of the same chunks do not discard anything", "[core][change-tracker]")
{
    // Compaction drops replaced changes, so changing few chunks many times never needs a full rebuild
    ChangeTracker tracker(4);
    Reader reader;
    for (int32_t i = 0; i < 1000; ++i)
    {
        tracker.MarkChanged(A);
        tracker.MarkChanged(B);
        tracker.MarkChanged(C);
    }
    reader.Read(tracker);
    CHECK_FALSE(reader.NeededFullRebuild);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ A, B, C });
}

TEST_CASE("A reader that fell too far behind is told to rebuild everything", "[core][change-tracker]")
{
    constexpr int32_t maxTracked = 4;
    ChangeTracker tracker(maxTracked);
    Reader upToDate;
    Reader behind;

    // One more distinct chunk than the compaction threshold changes, so compaction keeps only the last maxTracked chunks
    constexpr int32_t changeCount = ChangeTracker::CompactThresholdFactor * maxTracked + 1;
    constexpr int32_t firstKept = changeCount - maxTracked;
    for (int32_t i = 0; i < changeCount; ++i)
    {
        tracker.MarkChanged(ChunkCoord{ i, 0, 0 });
        if (i == firstKept - 1)
        {
            upToDate.Read(tracker);   // Sees every change up to the last discarded one
        }
    }

    behind.Read(tracker);
    CHECK(behind.NeededFullRebuild);
    CHECK(behind.Changes.empty());
    CHECK(behind.LastSeen == tracker.GetRevision());

    // A reader that saw the discarded changes still gets the rest
    upToDate.Read(tracker);
    CHECK_FALSE(upToDate.NeededFullRebuild);
    std::vector<ChunkCoord> kept;
    for (int32_t i = firstKept; i < changeCount; ++i)
    {
        kept.push_back(ChunkCoord{ i, 0, 0 });
    }
    CHECK(upToDate.Coords() == kept);

    // After rebuilding, the reader continues normally
    tracker.MarkChanged(D);
    behind.Read(tracker);
    CHECK_FALSE(behind.NeededFullRebuild);
    CHECK(behind.Coords() == std::vector<ChunkCoord>{ D });
}

TEST_CASE("A callback can read the same tracker again and record to another tracker", "[core][change-tracker]")
{
    ChangeTracker terrain(16);
    ChangeTracker water(16);
    terrain.MarkChanged(A);
    terrain.MarkChanged(B);

    int32_t nestedCount = 0;
    const ChangeReadResult result = terrain.ForEachChangedChunk(0, [&](const ChunkChange& change) {
        (void)terrain.ForEachChangedChunk(0, [&nestedCount](const ChunkChange&) { ++nestedCount; });
        water.MarkChanged(change.Coord);
    });
    CHECK_FALSE(result.NeedsFullRebuild);
    CHECK(nestedCount == 4);   // 2 changes read again in each of the 2 callbacks

    Reader reader;
    reader.Read(water);
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ A, B });

    // After the reads, the tracker that was read records changes again
    terrain.MarkChanged(C);
    CHECK(terrain.GetRevision() == 3);
}

TEST_CASE("A reader that collects the changes first can record while going through them", "[core][change-tracker]")
{
    ChangeTracker tracker(1);
    tracker.MarkChanged(A);
    tracker.MarkChanged(B);

    std::vector<ChunkChange> buffer;
    const uint64_t lastSeen = tracker.ForEachChangedChunk(0, [&buffer](const ChunkChange& change) {
        buffer.push_back(change);
    }).Revision;
    for (const ChunkChange& change : buffer)
    {
        tracker.MarkRemoved(change.Coord);   // Compacts the log, but the buffer is the reader's own
    }

    Reader reader;
    reader.LastSeen = lastSeen;
    reader.Read(tracker);
    CHECK_FALSE(reader.NeededFullRebuild);
    REQUIRE(reader.Coords() == std::vector<ChunkCoord>{ A, B });
    CHECK(reader.Changes[0].Kind == ChunkChangeKind::Removed);
    CHECK(reader.Changes[1].Kind == ChunkChangeKind::Removed);
}

TEST_CASE("The same calls give the same changes in the same order", "[core][change-tracker]")
{
    const auto run = []
    {
        ChangeTracker tracker(8);
        Reader reader;
        std::vector<ChunkChange> all;
        for (int32_t i = 0; i < 200; ++i)
        {
            const ChunkCoord chunk{ (i * 7) % 13, i % 3, 0 };
            if (i % 5 == 0)
            {
                tracker.MarkRemoved(chunk);
            }
            else
            {
                tracker.MarkChanged(chunk);
            }
            if (i % 17 == 0)
            {
                reader.Read(tracker);
                all.insert(all.end(), reader.Changes.begin(), reader.Changes.end());
            }
        }
        std::vector<ChunkCoord> coords;
        for (const ChunkChange& change : all)
        {
            coords.push_back(change.Coord);
        }
        return coords;
    };

    CHECK(run() == run());
}

TEST_CASE("A tracker can be moved and stored in a Result", "[core][change-tracker]")
{
    STATIC_CHECK(std::is_nothrow_move_constructible_v<ChangeTracker>);
    STATIC_CHECK_FALSE(std::is_copy_constructible_v<ChangeTracker>);

    ChangeTracker source(16);
    source.MarkChanged(A);

    fudo::core::Result<ChangeTracker> result{ std::move(source) };
    REQUIRE(result.HasValue());

    Reader reader;
    reader.Read(result.GetValue());
    CHECK(reader.Coords() == std::vector<ChunkCoord>{ A });
}

#if FUDO_ENABLE_ASSERTS

TEST_CASE("Misusing the tracker is caught by FUDO_ASSERT", "[core][change-tracker]")
{
    const fudo::test::ScopedAssertSpy spy;

    SECTION("maxTrackedChunks must be more than 0")
    {
        const ChangeTracker tracker(0);
        CHECK(spy.GetFailureCount() == 1);
    }

    SECTION("since must not be newer than the latest revision")
    {
        ChangeTracker tracker(16);
        tracker.MarkChanged(A);
        (void)tracker.ForEachChangedChunk(5, [](const ChunkChange&) {});
        CHECK(spy.GetFailureCount() == 1);
    }

    SECTION("A callback must not record changes to the tracker it reads, and such changes are not recorded")
    {
        // With 1 tracked chunk, recording a third change would compact the log while it is being read
        ChangeTracker tracker(1);
        tracker.MarkChanged(A);
        tracker.MarkChanged(B);

        Reader reader;
        reader.LastSeen = tracker.ForEachChangedChunk(0, [&tracker](const ChunkChange&) {
            tracker.MarkChanged(C);
            tracker.MarkRemoved(D);
        }).Revision;
        CHECK(spy.GetFailureCount() == 4);   // 2 calls in each of the 2 callbacks
        CHECK(tracker.GetRevision() == 2);

        // Recording works again after the read
        tracker.MarkChanged(C);
        reader.Read(tracker);
        CHECK(reader.Coords() == std::vector<ChunkCoord>{ C });
    }
}

#endif
