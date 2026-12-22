// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <type_traits>

#include "fudo/core/geometry/ShapeCells.h"

// Checks the types of ShapeCells.h with the core settings (see tests/CMakeLists.txt)

namespace fudo::core
{
namespace
{
static_assert(std::is_trivially_copyable_v<ConvexShape>);
static_assert(std::is_trivially_copyable_v<CapsuleShape>);

// The columns are given as const boxes, with their tops
template <class Fn>
constexpr bool CanVisitColumnsWith = requires(const GridSpace& space, const CapsuleShape& shape, const CellBox& area, Fn fn) {
    ForEachCellColumnInShape(space, shape, ShapeCoverage::CellCenters, area, fn).IsSuccess();
};
static_assert(CanVisitColumnsWith<void (*)(const CellBox&, double)>);
static_assert(!CanVisitColumnsWith<void (*)(CellBox&, double)>);
static_assert(!CanVisitColumnsWith<void (*)(const CellBox&)>);
} // namespace
} // namespace fudo::core
