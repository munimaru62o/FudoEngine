// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <type_traits>

#include "Fakes/AssertSpy.h"
#include "Support/CoreStringMakers.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"

using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnCoord;
using fudo::core::GridSpace;
using fudo::core::IsInCoordRange;
using fudo::core::TryMakeCoord;
using fudo::core::WorldPos;

namespace
{
/** True when CellToLocal accepts a C (checked without a compile error, through a concept). */
template <class C>
concept AcceptedByCellToLocal = requires(const GridSpace& space, const C& coord) { CellToLocal(space, coord); };

/** True when Dot and Cross accept two C. */
template <class C>
concept HasProducts = requires(const C& coord) {
    Dot(coord, coord);
    Cross(coord, coord);
};
} // namespace

TEST_CASE("IsInCoordRange accepts exactly the values of int32_t", "[core][coord]")
{
    constexpr int64_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int64_t Highest = std::numeric_limits<int32_t>::max();
    STATIC_REQUIRE(IsInCoordRange(0));
    STATIC_REQUIRE(IsInCoordRange(Lowest));
    STATIC_REQUIRE(IsInCoordRange(Highest));
    STATIC_REQUIRE_FALSE(IsInCoordRange(Lowest - 1));
    STATIC_REQUIRE_FALSE(IsInCoordRange(Highest + 1));
}

TEST_CASE("TryMakeCoord gives a coordinate only if every component is within int32_t", "[core][coord]")
{
    constexpr int64_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int64_t Highest = std::numeric_limits<int32_t>::max();
    STATIC_REQUIRE(TryMakeCoord<ColumnCoord>(Lowest, Highest) == ColumnCoord{ INT32_MIN, INT32_MAX });
    STATIC_REQUIRE(TryMakeCoord<ColumnChunkCoord>(-1, 2) == ColumnChunkCoord{ -1, 2 });
    STATIC_REQUIRE_FALSE(TryMakeCoord<ColumnCoord>(Lowest - 1, 0).has_value());
    STATIC_REQUIRE_FALSE(TryMakeCoord<ColumnCoord>(0, Highest + 1).has_value());
}

TEST_CASE("Coordinate types have the documented component types", "[core][coord]")
{
    STATIC_REQUIRE(std::is_same_v<WorldPos::ValueType, double>);
    STATIC_REQUIRE(std::is_same_v<CellCoord::ValueType, int32_t>);
    STATIC_REQUIRE(std::is_same_v<ChunkCoord::ValueType, int32_t>);
}

TEST_CASE("Coordinate types with the same components are still different types", "[core][coord]")
{
    STATIC_REQUIRE_FALSE(std::is_same_v<CellCoord, ChunkCoord>);
    STATIC_REQUIRE_FALSE(std::is_convertible_v<ChunkCoord, CellCoord>);
    STATIC_REQUIRE_FALSE(std::is_convertible_v<CellCoord, ChunkCoord>);

    // Passing a chunk where a cell is expected does not compile
    STATIC_REQUIRE(AcceptedByCellToLocal<CellCoord>);
    STATIC_REQUIRE_FALSE(AcceptedByCellToLocal<ChunkCoord>);
}

TEST_CASE("Coordinate types are plain aggregates", "[core][coord]")
{
    STATIC_REQUIRE(std::is_aggregate_v<CellCoord>);
    STATIC_REQUIRE(std::is_trivially_copyable_v<CellCoord>);
    STATIC_REQUIRE(std::is_standard_layout_v<CellCoord>);
    STATIC_REQUIRE(sizeof(CellCoord) == 3 * sizeof(int32_t));
    STATIC_REQUIRE(sizeof(WorldPos) == 3 * sizeof(double));

    const CellCoord zero{};
    CHECK(zero == CellCoord{ 0, 0, 0 });

    const WorldPos pos{ 1.5, -2.0, 0.25 };
    CHECK(pos.X == 1.5);
    CHECK(pos.Y == -2.0);
    CHECK(pos.Z == 0.25);
}

TEST_CASE("Coordinates add and subtract per component", "[core][coord]")
{
    const CellCoord cell{ 3, -2, 0 };
    CHECK(cell + CellCoord{ 1, 0, -1 } == CellCoord{ 4, -2, -1 });
    CHECK(cell - CellCoord{ 1, 0, -1 } == CellCoord{ 2, -2, 1 });

    const ChunkCoord chunk{ -1, 0, 1 };
    CHECK(chunk + ChunkCoord{ 1, 1, 1 } == ChunkCoord{ 0, 1, 2 });
    CHECK(chunk - ChunkCoord{ 1, 1, 1 } == ChunkCoord{ -2, -1, 0 });
}

TEST_CASE("Positions have a dot and a cross product", "[core][coord]")
{
    const WorldPos x{ 1.0, 0.0, 0.0 };
    const WorldPos y{ 0.0, 1.0, 0.0 };
    const WorldPos z{ 0.0, 0.0, 1.0 };
    CHECK(Cross(x, y) == z);
    CHECK(Cross(y, z) == x);
    CHECK(Cross(z, x) == y);
    CHECK(Cross(y, x) == WorldPos{ 0.0, 0.0, -1.0 });

    const WorldPos a{ 1.0, 2.0, 3.0 };
    const WorldPos b{ 4.0, -5.0, 6.0 };
    CHECK(Dot(a, b) == 12.0);
    CHECK(Cross(a, b) == WorldPos{ 27.0, 6.0, -13.0 });

    STATIC_REQUIRE(HasProducts<WorldPos>);
    STATIC_REQUIRE_FALSE(HasProducts<CellCoord>);
}

TEST_CASE("operator[] reads and writes the component along each axis", "[core][coord]")
{
    CellCoord cell{ 1, 2, 3 };
    for (int32_t axis = 0; axis < CellCoord::AxisCount; ++axis)
    {
        cell[axis] += 10 * (axis + 1);
    }
    CHECK(cell == CellCoord{ 11, 22, 33 });
    const CellCoord& constCell = cell;
    CHECK(constCell[0] == 11);
    CHECK(constCell[1] == 22);
    CHECK(constCell[2] == 33);

    ColumnCoord column{ 4, 5 };
    for (int32_t axis = 0; axis < ColumnCoord::AxisCount; ++axis)
    {
        column[axis] = -column[axis];
    }
    CHECK(column == ColumnCoord{ -4, -5 });
}

TEST_CASE("GetOtherAxes gives the two other axes in increasing order", "[core][coord]")
{
    using Axes = std::array<int32_t, 2>;
    CHECK(CellCoord::GetOtherAxes(0) == Axes{ 1, 2 });
    CHECK(CellCoord::GetOtherAxes(1) == Axes{ 0, 2 });
    CHECK(CellCoord::GetOtherAxes(2) == Axes{ 0, 1 });
}

#if FUDO_ENABLE_ASSERTS
TEST_CASE("GetOtherAxes catches an axis that does not exist with an assert", "[core][coord]")
{
    const int32_t axis = GENERATE(-1, 3);
    const fudo::tests::ScopedAssertSpy spy;
    CHECK(WorldPos::GetOtherAxes(axis) == std::array<int32_t, 2>{ 0, 2 });
    CHECK(spy.GetFailureCount() == 1);
}

TEST_CASE("operator[] of Vec3 catches an axis that does not exist with an assert", "[core][coord]")
{
    const int32_t axis = GENERATE(-1, 3);
    const fudo::tests::ScopedAssertSpy spy;
    const WorldPos pos{ 1.0, 2.0, 3.0 };
    CHECK(pos[axis] == pos.Z);
    CHECK(spy.GetFailureCount() == 1);
}

TEST_CASE("operator[] of Vec2 catches an axis that does not exist with an assert", "[core][coord]")
{
    const int32_t axis = GENERATE(-1, 2);
    const fudo::tests::ScopedAssertSpy spy;
    const ColumnCoord column{ 1, 2 };
    CHECK(column[axis] == column.Y);
    CHECK(spy.GetFailureCount() == 1);
}
#endif
