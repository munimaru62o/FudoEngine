// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <vector>

#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ForEachCellInBox;

namespace
{
constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
constexpr int64_t MaxCount = std::numeric_limits<int64_t>::max();
} // namespace

TEST_CASE("A box with Min at or below Max on every axis has cells", "[core][cellbox]")
{
    STATIC_REQUIRE_FALSE(IsEmpty(CellBox{ CellCoord{ 1, 2, 3 }, CellCoord{ 1, 2, 3 } })); // One cell
    STATIC_REQUIRE_FALSE(IsEmpty(CellBox{ CellCoord{ -4, -4, -4 }, CellCoord{ 3, 3, 3 } }));
}

TEST_CASE("A box with Min above Max on any axis is empty", "[core][cellbox]")
{
    STATIC_REQUIRE(IsEmpty(fudo::core::EmptyCellBox));
    STATIC_REQUIRE(IsEmpty(CellBox{ CellCoord{ 1, 0, 0 }, CellCoord{ 0, 0, 0 } }));
    STATIC_REQUIRE(IsEmpty(CellBox{ CellCoord{ 0, 1, 0 }, CellCoord{ 0, 0, 0 } }));
    STATIC_REQUIRE(IsEmpty(CellBox{ CellCoord{ 0, 0, 1 }, CellCoord{ 0, 0, 0 } }));
}

TEST_CASE("IsInBox includes both corners and no cell beyond them on any axis", "[core][cellbox]")
{
    const CellBox box{ CellCoord{ -1, 2, 3 }, CellCoord{ 1, 2, 5 } };
    CHECK(fudo::core::IsInBox(box, box.Min));
    CHECK(fudo::core::IsInBox(box, box.Max));
    for (int32_t axis = 0; axis < CellCoord::AxisCount; ++axis)
    {
        CellCoord before = box.Min;
        --before[axis];
        CellCoord after = box.Max;
        ++after[axis];
        CHECK_FALSE(fudo::core::IsInBox(box, before));
        CHECK_FALSE(fudo::core::IsInBox(box, after));
    }
    CHECK_FALSE(fudo::core::IsInBox(fudo::core::EmptyCellBox, CellCoord{ 0, 0, 0 }));
}

TEST_CASE("HasMoreCellsThan compares the cell count with the limit", "[core][cellbox]")
{
    // 2 x 3 x 4 = 24 cells
    constexpr CellBox box{ CellCoord{ 0, 0, 0 }, CellCoord{ 1, 2, 3 } };
    STATIC_REQUIRE(HasMoreCellsThan(box, 23));
    STATIC_REQUIRE_FALSE(HasMoreCellsThan(box, 24)); // Exactly the limit is not more
    STATIC_REQUIRE_FALSE(HasMoreCellsThan(box, 25));

    constexpr CellBox oneCell{ CellCoord{ -5, -5, -5 }, CellCoord{ -5, -5, -5 } };
    STATIC_REQUIRE(HasMoreCellsThan(oneCell, 0));
    STATIC_REQUIRE_FALSE(HasMoreCellsThan(oneCell, 1));
}

TEST_CASE("An empty box has no cells for HasMoreCellsThan", "[core][cellbox]")
{
    constexpr CellBox empty{ CellCoord{ 1, 0, 0 }, CellCoord{ 0, 0, 0 } };
    STATIC_REQUIRE_FALSE(HasMoreCellsThan(empty, 0));
    STATIC_REQUIRE(HasMoreCellsThan(empty, -1));
}

TEST_CASE("HasMoreCellsThan is exact for boxes whose cell count does not fit in int64_t", "[core][cellbox]")
{
    // 2^32 cells per side, 2^96 in all
    constexpr CellBox whole{ CellCoord{ Lowest, Lowest, Lowest }, CellCoord{ Highest, Highest, Highest } };
    STATIC_REQUIRE(HasMoreCellsThan(whole, MaxCount));

    // 2^21 cells per side, 2^63 in all: one more than the largest int64_t
    constexpr int32_t Side = int32_t{ 1 } << 21;
    constexpr CellBox justOver{ CellCoord{ 0, 0, 0 }, CellCoord{ Side - 1, Side - 1, Side - 1 } };
    STATIC_REQUIRE(HasMoreCellsThan(justOver, MaxCount));

    // 2^31 x 2^31 x 1 = 2^62 cells, which fits
    constexpr int64_t Count62 = int64_t{ 1 } << 62;
    constexpr CellBox large{ CellCoord{ 0, 0, 0 }, CellCoord{ Highest, Highest, 0 } };
    STATIC_REQUIRE_FALSE(HasMoreCellsThan(large, Count62));
    STATIC_REQUIRE(HasMoreCellsThan(large, Count62 - 1));
}

TEST_CASE("ForEachCellInBox visits every cell once, along X first, then Y, then Z", "[core][cellbox]")
{
    std::vector<CellCoord> cells;
    ForEachCellInBox(CellBox{ CellCoord{ -1, 0, 5 }, CellCoord{ 0, 1, 6 } }, [&](const CellCoord& cell) { cells.push_back(cell); });
    const std::vector<CellCoord> expected{
        CellCoord{ -1, 0, 5 },
        CellCoord{ 0, 0, 5 },
        CellCoord{ -1, 1, 5 },
        CellCoord{ 0, 1, 5 },
        CellCoord{ -1, 0, 6 },
        CellCoord{ 0, 0, 6 },
        CellCoord{ -1, 1, 6 },
        CellCoord{ 0, 1, 6 },
    };
    CHECK(cells == expected);
}

TEST_CASE("ForEachCellInBox calls nothing for an empty box, and ends at the largest coordinate", "[core][cellbox]")
{
    int32_t count = 0;
    ForEachCellInBox(fudo::core::EmptyCellBox, [&](const CellCoord&) { ++count; });
    CHECK(count == 0);

    // A box empty only on X returns at once, without running through its Y and Z ranges (2^64 times)
    ForEachCellInBox(CellBox{ CellCoord{ 1, Lowest, Lowest }, CellCoord{ 0, Highest, Highest } }, [&](const CellCoord&) { ++count; });
    CHECK(count == 0);

    std::vector<CellCoord> cells;
    ForEachCellInBox(CellBox{ CellCoord{ Highest - 1, Highest, Highest }, CellCoord{ Highest, Highest, Highest } },
        [&](const CellCoord& cell) { cells.push_back(cell); });
    CHECK(cells == std::vector<CellCoord>{ CellCoord{ Highest - 1, Highest, Highest }, CellCoord{ Highest, Highest, Highest } });
}
