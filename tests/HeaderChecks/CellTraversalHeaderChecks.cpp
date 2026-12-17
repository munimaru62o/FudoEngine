// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstdint>

#include "fudo/core/geometry/CellTraversal.h"

// Compiles CellTraversal.h with the core settings (see tests/CMakeLists.txt).
// ForEachCellOnSegment is a template that is only compiled where it is called,
// and no core .cpp calls it, so it is called here.

namespace fudo::core
{
namespace
{
// ForEachCellOnSegment accepts only a function that takes a const CellCoord& and returns something usable as a bool
template <class Fn>
constexpr bool CanTraverseWith =
    requires(const GridSpace& space, const WorldPos& pos, Fn fn) { ForEachCellOnSegment(space, pos, pos, fn).IsSuccess(); };
static_assert(CanTraverseWith<bool (*)(const CellCoord&)>);
static_assert(!CanTraverseWith<void (*)(const CellCoord&)>); // Must say whether to go on
static_assert(!CanTraverseWith<bool (*)(CellCoord&)>);       // Cells are given as const
static_assert(!CanTraverseWith<bool (*)(int)>);

[[maybe_unused]] int32_t CountCells(const GridSpace& space, const WorldPos& from, const WorldPos& to)
{
    int32_t count = 0;
    const ValidationResult result = ForEachCellOnSegment(space, from, to, [&count](const CellCoord&) {
        ++count;
        return true;
    });
    return result.IsSuccess() ? count : -1;
}
} // namespace
} // namespace fudo::core
