// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstddef>
#include <type_traits>

#include "fudo/core/grid/CellBoxLayout.h"
#include "fudo/core/space/Coord.h"

// Compiles CellBoxLayout.h with the core settings (see tests/CMakeLists.txt).

namespace fudo::core
{
namespace
{
// Cheap to copy, so it is given out by value
static_assert(std::is_trivially_copyable_v<CellBoxLayout>);

[[maybe_unused]] std::size_t GetNextIndex(const CellBoxLayout& layout, const CellCoord& cell)
{
    return layout.ToIndex(layout.ToLocal(cell)) + layout.GetStride(AxisX);
}
} // namespace
} // namespace fudo::core
