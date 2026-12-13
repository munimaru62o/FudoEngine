// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

// Compiles the FudoTerrain headers with the core settings (see tests/CMakeLists.txt).
// Terrain::ForEachChangedChunk is a template that is only compiled where it is called,
// and no FudoTerrain .cpp calls it, so it is called here.

#include <cstdint>
#include <type_traits>

#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Terrain.h"

namespace fudo::terrain
{
    namespace
    {
        // Commands are plain data
        static_assert(std::is_trivially_copyable_v<EditCommand>);

        static_assert(std::is_nothrow_move_constructible_v<Terrain>);
        static_assert(std::is_nothrow_move_assignable_v<Terrain>);
        static_assert(!std::is_copy_constructible_v<Terrain>);
        static_assert(!std::is_copy_assignable_v<Terrain>);

        // ForEachChangedChunk accepts only a function that can be called with const TerrainChunkChange&
        template <class Fn>
        constexpr bool CanReadWith = requires(const Terrain& terrain, Fn fn) { terrain.ForEachChangedChunk(0, fn); };
        static_assert(CanReadWith<void (*)(const TerrainChunkChange&)>);
        static_assert(!CanReadWith<void (*)(int)>);
        static_assert(!CanReadWith<void (*)(TerrainChunkChange&)>);   // Changes are given as const

        [[maybe_unused]] uint64_t ReadTerrain(const Terrain& terrain)
        {
            int32_t count = 0;
            const core::ChangeReadResult result = terrain.ForEachChangedChunk(0, [&count](const TerrainChunkChange&) { ++count; });
            return result.Revision + static_cast<uint64_t>(count);
        }
    }
}
