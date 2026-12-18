// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstdint>

#include "fudo/core/space/BoxChunks.h"

// Compiles BoxChunks.h with the core settings (see tests/CMakeLists.txt).
// ForEachChunkInBox is a template that is only compiled where it is called, so it is called here too.

namespace fudo::core
{
namespace
{
// ForEachChunkInBox accepts only a function that takes the chunk and the part of the box in it
template <class Fn>
constexpr bool CanSplitWith = requires(const GridSpace& space, const CellBox& box, Fn fn) { ForEachChunkInBox(space, box, fn); };
static_assert(CanSplitWith<void (*)(const ChunkCoord&, const CellBox&)>);
static_assert(!CanSplitWith<void (*)(ChunkCoord&, const CellBox&)>); // Given as const
static_assert(!CanSplitWith<void (*)(const ChunkCoord&)>);

[[maybe_unused]] int32_t CountChunks(const GridSpace& space, const CellBox& box)
{
    int32_t count = 0;
    ForEachChunkInBox(space, box, [&count](const ChunkCoord&, const CellBox&) { ++count; });
    return count;
}
} // namespace
} // namespace fudo::core
