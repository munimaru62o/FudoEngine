// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstddef>

#include "fudo/core/space/GridSpace.h"

// Compiles GridSpace.h with the core settings (see tests/CMakeLists.txt), with a use of its template.

namespace fudo::core
{
namespace
{
[[maybe_unused]] std::size_t CountCellsInChunk(const GridSpace& space)
{
    std::size_t count = 0;
    ForEachCellInChunk(space, [&](std::size_t, const CellCoord&) { ++count; });
    return count;
}
} // namespace
} // namespace fudo::core
