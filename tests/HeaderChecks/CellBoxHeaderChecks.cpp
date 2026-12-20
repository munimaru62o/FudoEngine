// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstdint>

#include "fudo/core/space/CellBox.h"

// Compiles CellBox.h with the core settings (see tests/CMakeLists.txt), with a use of each template.

namespace fudo::core
{
namespace
{
[[maybe_unused]] int64_t CountCells(const CellBox& box)
{
    int64_t count = 0;
    ForEachCellInBox(box, [&](const CellCoord&) { ++count; });
    return count;
}
} // namespace
} // namespace fudo::core
