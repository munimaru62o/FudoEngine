// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <concepts>
#include <cstdint>
#include <functional>

#include "fudo/core/space/Coord.h"

namespace fudo::core
{
/**
 * @struct CellBox
 * @brief A box of cells from Min to Max, with both ends included.
 *
 * Both ends are included, so a box can end at the largest cell coordinate,
 * and a box of one cell has Min == Max.
 * A box with Min above Max on an axis has no cells (see IsEmpty).
 * Functions that take a box say what they do with an empty one.
 *
 * Like CellCoord, which grid the box belongs to is not part of the type.
 */
struct CellBox
{
    CellCoord Min;
    CellCoord Max;
};

/**
 * A box with no cells, for a function to return when it has none to give.
 * Only Min being above Max matters. The position means nothing, so check for an empty box with IsEmpty, not by comparing with this.
 */
inline constexpr CellBox EmptyCellBox{ CellCoord{ 0, 0, 0 }, CellCoord{ -1, -1, -1 } };

/** Whether the box has no cells: Min is above Max on some axis. */
[[nodiscard]] constexpr bool IsEmpty(const CellBox& box)
{
    return box.Min.X > box.Max.X || box.Min.Y > box.Max.Y || box.Min.Z > box.Max.Z;
}

[[nodiscard]] constexpr bool IsInBox(const CellBox& box, const CellCoord& cell)
{
    const auto isInRange = [&](int32_t axis) { return cell[axis] >= box.Min[axis] && cell[axis] <= box.Max[axis]; };
    return isInRange(AxisX) && isInRange(AxisY) && isInRange(AxisZ);
}

/**
 * Whether the box has more cells than limit (e.g. to reject a box that would take too long to fill).
 * Exact for any box, including one over the whole int32_t range, whose cell count does not fit in int64_t.
 * An empty box has 0 cells.
 */
[[nodiscard]] constexpr bool HasMoreCellsThan(const CellBox& box, int64_t limit)
{
    if (IsEmpty(box))
    {
        return limit < 0;
    }

    // Each extent fits in int64_t (at most 2^32), but their product may not (up to 2^96).
    // So each extent is checked against what is left of the limit before multiplying,
    // which keeps the count at or below the limit and never overflows.
    const int64_t extents[] = {
        int64_t{ box.Max.X } - box.Min.X + 1,
        int64_t{ box.Max.Y } - box.Min.Y + 1,
        int64_t{ box.Max.Z } - box.Min.Z + 1,
    };
    int64_t count = 1;
    for (const int64_t extent : extents)
    {
        if (extent > limit / count)
        {
            return true;
        }
        count *= extent;
    }
    return false;
}

/**
 * Calls fn(cell) for every cell of the box, along X first, then Y, then Z. Nothing is called for an empty box.
 * A box can end at the largest cell coordinate.
 */
template <class Fn>
    requires std::invocable<Fn&, const CellCoord&>
void ForEachCellInBox(const CellBox& box, Fn&& fn)
{
    // Without this, a box empty only on X would still run the Y and Z loops, up to 2^64 times
    if (IsEmpty(box))
    {
        return;
    }
    // int64_t, so the loops end at the largest coordinate too
    for (int64_t z = box.Min.Z; z <= box.Max.Z; ++z)
    {
        for (int64_t y = box.Min.Y; y <= box.Max.Y; ++y)
        {
            for (int64_t x = box.Min.X; x <= box.Max.X; ++x)
            {
                std::invoke(fn, CellCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(z) });
            }
        }
    }
}
} // namespace fudo::core
