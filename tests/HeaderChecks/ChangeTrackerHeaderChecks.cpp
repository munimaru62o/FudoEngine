// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

// Compiles ChangeTracker.h with the core settings (see tests/CMakeLists.txt).
// No core .cpp includes the header, and ForEachChangedChunk is a template that is only compiled where it is called,
// so every member is used here.

#include <cstdint>
#include <type_traits>

#include "fudo/core/ChangeTracker.h"

namespace fudo::core
{
    namespace
    {
        static_assert(std::is_nothrow_move_constructible_v<ChangeTracker>);
        static_assert(std::is_nothrow_move_assignable_v<ChangeTracker>);
        static_assert(!std::is_copy_constructible_v<ChangeTracker>);
        static_assert(!std::is_copy_assignable_v<ChangeTracker>);

        // ForEachChangedChunk accepts only a function that can be called with const ChunkChange&
        template <class Fn>
        constexpr bool CanReadWith = requires(const ChangeTracker& tracker, Fn fn) { tracker.ForEachChangedChunk(0, fn); };
        static_assert(CanReadWith<void (*)(const ChunkChange&)>);
        static_assert(!CanReadWith<void (*)(int)>);
        static_assert(!CanReadWith<void (*)(ChunkChange&)>);   // Changes are given as const

        [[maybe_unused]] uint64_t UseChangeTracker()
        {
            ChangeTracker tracker(4);
            tracker.MarkChanged(ChunkCoord{ 0, 0, 0 });
            tracker.MarkRemoved(ChunkCoord{ 1, 0, 0 });

            int32_t count = 0;
            const ChangeReadResult result = tracker.ForEachChangedChunk(0, [&count](const ChunkChange&) { ++count; });
            return result.NeedsFullRebuild ? 0 : result.Revision + static_cast<uint64_t>(count) + tracker.GetRevision();
        }

        // ForEachChangedChunk calls fn through std::invoke, the same way std::invocable checks it,
        // so anything the constraint accepts also compiles, including a pointer to a member of ChunkChange
        [[maybe_unused]] uint64_t ReadWithMemberPointer()
        {
            ChangeTracker tracker(4);
            tracker.MarkChanged(ChunkCoord{ 0, 0, 0 });
            return tracker.ForEachChangedChunk(0, &ChunkChange::Revision).Revision;
        }
    }
}
