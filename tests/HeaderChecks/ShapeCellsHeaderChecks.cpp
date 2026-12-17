// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstdint>
#include <span>
#include <type_traits>

#include "fudo/core/geometry/ShapeCells.h"

// Compiles ShapeCells.h with the core settings (see tests/CMakeLists.txt).
// Its templates are only compiled where they are called, and no core .cpp calls them, so they are called here.

namespace fudo::core
{
namespace
{
static_assert(std::is_trivially_copyable_v<ConvexShape>);
static_assert(std::is_trivially_copyable_v<CapsuleShape>);

// The cells are given as const boxes
template <class Fn>
constexpr bool CanVisitRowsWith = requires(const GridSpace& space, const CapsuleShape& shape, const CellBox& area, Fn fn) {
    ForEachCellRowInShape(space, shape, ShapeCoverage::CellCenters, area, fn).IsSuccess();
};
static_assert(CanVisitRowsWith<void (*)(const CellBox&)>);
static_assert(!CanVisitRowsWith<void (*)(CellBox&)>);

template <class Shape>
int32_t CountRows(const GridSpace& space, const Shape& shape, const CellBox& area)
{
    int32_t count = 0;
    const ValidationResult result = ForEachCellRowInShape(space, shape, ShapeCoverage::TouchedCells, area, [&count](const CellBox&) { ++count; });
    return result.IsSuccess() ? count : -1;
}

[[maybe_unused]] int32_t CountAll(const GridSpace& space, const CellBox& area, std::span<const double> heights)
{
    int32_t count = CountRows(space, ConvexShape{}, area) + CountRows(space, CapsuleShape{}, area);
    const ValidationResult result = ForEachCellColumnInGround(space, area, heights, [&count](const CellBox&) { ++count; });
    return result.IsSuccess() ? count : -1;
}
} // namespace
} // namespace fudo::core
