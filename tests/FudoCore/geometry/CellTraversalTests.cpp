// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/geometry/CellTraversal.h"
#include "fudo/core/space/GridSpace.h"

using fudo::core::CellCoord;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::WorldPos;

namespace
{
/** 0.5 m cells. The traversal does not use chunks. */
constexpr GridSpace TerrainSpace{ 0.5, 4 };

/** Every cell on the segment, which must be in the range of cell coordinates. */
std::vector<CellCoord> CellsOnSegment(const WorldPos& from, const WorldPos& to)
{
    std::vector<CellCoord> cells;
    const fudo::core::ValidationResult result = ForEachCellOnSegment(TerrainSpace, from, to, [&cells](const CellCoord& cell) {
        cells.push_back(cell);
        return true;
    });
    REQUIRE(result.IsSuccess());
    return cells;
}

/** The number of axes along which two cells differ by one, with the rest equal: 1 for cells that share a face. */
int32_t CountFaceSteps(const CellCoord& a, const CellCoord& b)
{
    const int64_t dx = std::llabs(int64_t{ b.X } - a.X);
    const int64_t dy = std::llabs(int64_t{ b.Y } - a.Y);
    const int64_t dz = std::llabs(int64_t{ b.Z } - a.Z);
    if (dx > 1 || dy > 1 || dz > 1)
    {
        return -1;
    }
    return static_cast<int32_t>(dx + dy + dz);
}
} // namespace

TEST_CASE("A segment inside one cell gives only that cell", "[core][cell-traversal]")
{
    const std::vector<CellCoord> cells = CellsOnSegment(WorldPos{ 0.1, 0.1, 0.1 }, WorldPos{ 0.4, 0.2, 0.3 });
    CHECK(cells == std::vector<CellCoord>{ CellCoord{ 0, 0, 0 } });
}

TEST_CASE("A segment along an axis gives the cells in a row, in order from its start", "[core][cell-traversal]")
{
    SECTION("Up")
    {
        const std::vector<CellCoord> cells = CellsOnSegment(WorldPos{ 0.1, 0.1, 0.1 }, WorldPos{ 1.6, 0.1, 0.1 });
        CHECK(cells == std::vector<CellCoord>{ CellCoord{ 0, 0, 0 }, CellCoord{ 1, 0, 0 }, CellCoord{ 2, 0, 0 }, CellCoord{ 3, 0, 0 } });
    }
    SECTION("Down, into negative cells")
    {
        const std::vector<CellCoord> cells = CellsOnSegment(WorldPos{ 0.1, 0.1, 0.1 }, WorldPos{ 0.1, 0.1, -0.9 });
        CHECK(cells == std::vector<CellCoord>{ CellCoord{ 0, 0, 0 }, CellCoord{ 0, 0, -1 }, CellCoord{ 0, 0, -2 } });
    }
    SECTION("Down from a start exactly on a cell boundary")
    {
        // 0.5 belongs to cell 1, whose min corner it is, so the next cell comes right away
        const std::vector<CellCoord> cells = CellsOnSegment(WorldPos{ 0.5, 0.1, 0.1 }, WorldPos{ 0.1, 0.1, 0.1 });
        CHECK(cells == std::vector<CellCoord>{ CellCoord{ 1, 0, 0 }, CellCoord{ 0, 0, 0 } });
    }
}

TEST_CASE("A slanted segment steps along the axis whose boundary it crosses first", "[core][cell-traversal]")
{
    // Crosses x = 0.5 at t = 0.5, before y = 0.5 at t = 0.8
    const std::vector<CellCoord> cells = CellsOnSegment(WorldPos{ 0.1, 0.1, 0.1 }, WorldPos{ 0.9, 0.6, 0.1 });
    CHECK(cells == std::vector<CellCoord>{ CellCoord{ 0, 0, 0 }, CellCoord{ 1, 0, 0 }, CellCoord{ 1, 1, 0 } });
}

TEST_CASE("A segment through a corner of cells also gives a cell beside the corner", "[core][cell-traversal]")
{
    // Crosses x = 0.5 and y = 0.5 at the same point. X is stepped first, so cell (1, 0, 0) is given too
    const std::vector<CellCoord> cells = CellsOnSegment(WorldPos{ 0.25, 0.25, 0.1 }, WorldPos{ 0.75, 0.75, 0.1 });
    CHECK(cells == std::vector<CellCoord>{ CellCoord{ 0, 0, 0 }, CellCoord{ 1, 0, 0 }, CellCoord{ 1, 1, 0 } });
}

TEST_CASE("Boundaries crossed at the same point after earlier steps keep the order of the axes", "[core][cell-traversal]")
{
    // Crosses x = 1 and y = 0.5 together at t = 0.3, and x = 2 and y = 1 together at t = 0.7.
    // Adding the t between two boundaries to the last one would give 0.1 + 0.2 = 0.30000000000000004 for x,
    // after y's 0.3, and step along Y first
    const WorldPos from{ 0.25, 0.125, 0.125 };
    const std::vector<CellCoord> cells = CellsOnSegment(from, WorldPos{ 2.75, 1.375, 0.125 });
    CHECK(cells
        == std::vector<CellCoord>{
            CellCoord{ 0, 0, 0 },
            CellCoord{ 1, 0, 0 },
            CellCoord{ 2, 0, 0 },
            CellCoord{ 2, 1, 0 },
            CellCoord{ 3, 1, 0 },
            CellCoord{ 4, 1, 0 },
            CellCoord{ 4, 2, 0 },
            CellCoord{ 5, 2, 0 },
        });

    // Moving the end a little along Y makes the segment miss the corners, on one side or the other
    constexpr double Nudge = 1.0 / (1 << 20);
    SECTION("Ending a little lower crosses x first")
    {
        CHECK(CellsOnSegment(from, WorldPos{ 2.75, 1.375 - Nudge, 0.125 }) == cells);
    }
    SECTION("Ending a little higher crosses y first")
    {
        CHECK(CellsOnSegment(from, WorldPos{ 2.75, 1.375 + Nudge, 0.125 })
            == std::vector<CellCoord>{
                CellCoord{ 0, 0, 0 },
                CellCoord{ 1, 0, 0 },
                CellCoord{ 1, 1, 0 },
                CellCoord{ 2, 1, 0 },
                CellCoord{ 3, 1, 0 },
                CellCoord{ 3, 2, 0 },
                CellCoord{ 4, 2, 0 },
                CellCoord{ 5, 2, 0 },
            });
    }
}

TEST_CASE("Every segment gives face-to-face cells from the cell of its start to the cell of its end", "[core][cell-traversal]")
{
    const WorldPos from = GENERATE(WorldPos{ 0.1, 0.2, 0.3 }, WorldPos{ -3.7, 2.05, -0.6 }, WorldPos{ 0.0, 0.0, 0.0 });
    const WorldPos to = GENERATE(WorldPos{ 4.3, -1.9, 2.2 }, WorldPos{ -0.01, -0.01, -0.01 }, WorldPos{ 0.1, 7.6, 0.3 });
    CAPTURE(from, to);

    const std::vector<CellCoord> cells = CellsOnSegment(from, to);
    const CellCoord first = WorldToCell(TerrainSpace, from);
    const CellCoord last = WorldToCell(TerrainSpace, to);
    REQUIRE_FALSE(cells.empty());
    CHECK(cells.front() == first);
    CHECK(cells.back() == last);

    // One step per cell boundary crossed along each axis
    const int64_t steps = std::llabs(int64_t{ last.X } - first.X) + std::llabs(int64_t{ last.Y } - first.Y) + std::llabs(int64_t{ last.Z } - first.Z);
    CHECK(static_cast<int64_t>(cells.size()) == steps + 1);
    for (size_t i = 1; i < cells.size(); ++i)
    {
        CAPTURE(i);
        CHECK(CountFaceSteps(cells[i - 1], cells[i]) == 1);
    }
}

TEST_CASE("The traversal stops when the function returns false", "[core][cell-traversal]")
{
    std::vector<CellCoord> cells;
    const fudo::core::ValidationResult result =
        ForEachCellOnSegment(TerrainSpace, WorldPos{ 0.1, 0.1, 0.1 }, WorldPos{ 5.1, 0.1, 0.1 }, [&cells](const CellCoord& cell) {
        cells.push_back(cell);
        return cells.size() < 2;
    });
    CHECK(result.IsSuccess());
    CHECK(cells == std::vector<CellCoord>{ CellCoord{ 0, 0, 0 }, CellCoord{ 1, 0, 0 } });
}

TEST_CASE("A segment can reach the ends of the range of cell coordinates", "[core][cell-traversal]")
{
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    const double cellSize = TerrainSpace.CellSize;

    const WorldPos high{ (static_cast<double>(Highest) + 0.5) * cellSize, 0.1, 0.1 };
    const WorldPos belowHigh{ (static_cast<double>(Highest) - 0.5) * cellSize, 0.1, 0.1 };
    CHECK(CellsOnSegment(belowHigh, high) == std::vector<CellCoord>{ CellCoord{ Highest - 1, 0, 0 }, CellCoord{ Highest, 0, 0 } });

    const WorldPos low{ (static_cast<double>(Lowest) + 0.5) * cellSize, 0.1, 0.1 };
    const WorldPos aboveLow{ (static_cast<double>(Lowest) + 1.5) * cellSize, 0.1, 0.1 };
    CHECK(CellsOnSegment(aboveLow, low) == std::vector<CellCoord>{ CellCoord{ Lowest + 1, 0, 0 }, CellCoord{ Lowest, 0, 0 } });
}

TEST_CASE("A segment with an end outside the range of cell coordinates fails without giving any cell", "[core][cell-traversal]")
{
    const double pastHighest = (static_cast<double>(std::numeric_limits<int32_t>::max()) + 1.0) * TerrainSpace.CellSize;
    const WorldPos outside = GENERATE_COPY(WorldPos{ std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0 },
        WorldPos{ 0.0, std::numeric_limits<double>::infinity(), 0.0 },
        WorldPos{ 0.0, 0.0, pastHighest });
    const bool isStart = GENERATE(true, false);
    CAPTURE(outside, isStart);

    const WorldPos inside{ 0.1, 0.1, 0.1 };
    int32_t calls = 0;
    const fudo::core::ValidationResult result =
        ForEachCellOnSegment(TerrainSpace, isStart ? outside : inside, isStart ? inside : outside, [&calls](const CellCoord&) {
        ++calls;
        return true;
    });
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::OutOfRange);
    CHECK(calls == 0);
}
