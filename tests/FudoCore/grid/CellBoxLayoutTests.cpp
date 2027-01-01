// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>

#include "Support/CoreStringMakers.h"
#include "fudo/core/grid/CellBoxLayout.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"

using fudo::core::CellBox;
using fudo::core::CellBoxLayout;
using fudo::core::CellCoord;

TEST_CASE("CellBoxLayout puts the cells in the order of ForEachCellInBox", "[core][cell-box-layout]")
{
    const CellBox box{ CellCoord{ -2, 3, -1 }, CellCoord{ 1, 5, 0 } };
    const CellBoxLayout layout(box);
    CHECK(layout.GetSizes() == CellCoord{ 4, 3, 2 });
    CHECK(layout.GetCellCount() == 4 * 3 * 2);

    std::size_t next = 0;
    ForEachCellInBox(box, [&](const CellCoord& cell) {
        CAPTURE(cell);
        CHECK(layout.ToIndex(layout.ToLocal(cell)) == next);
        ++next;
    });
    CHECK(next == static_cast<std::size_t>(layout.GetCellCount()));
}

TEST_CASE("The stride of an axis leads to the next cell along it", "[core][cell-box-layout]")
{
    const CellBoxLayout layout(CellBox{ CellCoord{ 0, 0, 0 }, CellCoord{ 3, 2, 1 } });
    const CellCoord local{ 1, 1, 0 };
    for (int32_t axis = 0; axis < CellCoord::AxisCount; ++axis)
    {
        CAPTURE(axis);
        CellCoord next = local;
        ++next[axis];
        CHECK(layout.ToIndex(next) == layout.ToIndex(local) + layout.GetStride(axis));
    }
}

TEST_CASE("CellBoxLayout tells the cells in the box from those outside", "[core][cell-box-layout]")
{
    const CellBox box{ CellCoord{ -2, 3, -1 }, CellCoord{ 1, 5, 0 } };
    const CellBoxLayout layout(box);
    CHECK(layout.Contains(box.Min));
    CHECK(layout.Contains(box.Max));
    CHECK(layout.ContainsLocal(CellCoord{ 0, 0, 0 }));
    CHECK(layout.ContainsLocal(layout.GetSizes() - CellCoord{ 1, 1, 1 }));
    for (int32_t axis = 0; axis < CellCoord::AxisCount; ++axis)
    {
        CAPTURE(axis);
        CellCoord before = box.Min;
        --before[axis];
        CellCoord after = box.Max;
        ++after[axis];
        CHECK_FALSE(layout.Contains(before));
        CHECK_FALSE(layout.Contains(after));
        CHECK_FALSE(layout.ContainsLocal(before - box.Min));
        CHECK_FALSE(layout.ContainsLocal(after - box.Min));
    }
}

TEST_CASE("CellBoxLayout works at the ends of the cell coordinates", "[core][cell-box-layout]")
{
    constexpr int32_t First = std::numeric_limits<int32_t>::min();
    constexpr int32_t Last = std::numeric_limits<int32_t>::max();
    const CellBoxLayout low(CellBox{ CellCoord{ First, First, First }, CellCoord{ First + 1, First, First } });
    CHECK(low.ToLocal(CellCoord{ First + 1, First, First }) == CellCoord{ 1, 0, 0 });
    CHECK_FALSE(low.Contains(CellCoord{ Last, First, First }));
    const CellBoxLayout high(CellBox{ CellCoord{ Last, Last - 1, Last }, CellCoord{ Last, Last, Last } });
    CHECK(high.ToLocal(CellCoord{ Last, Last, Last }) == CellCoord{ 0, 1, 0 });
    CHECK_FALSE(high.Contains(CellCoord{ First, Last, Last }));
    // Every cell along one axis that fits in the count, more than the coordinates on one side of the origin
    const CellBoxLayout longest(CellBox{ CellCoord{ First, 0, 0 }, CellCoord{ -2, 0, 0 } });
    CHECK(longest.GetCellCount() == CellBoxLayout::MaxCellCount);
}
