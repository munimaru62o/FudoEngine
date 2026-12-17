// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <numbers>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/geometry/ShapeCells.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/GridSpace.h"

using fudo::core::CapsuleShape;
using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::CellToWorldCenter;
using fudo::core::ConvexShape;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::MaxShapeCoordinate;
using fudo::core::NoGroundHeight;
using fudo::core::ShapeCoverage;
using fudo::core::ValidationResult;
using fudo::core::WorldPos;

namespace
{
/** 0.5 m cells. The shapes do not use chunks. */
constexpr GridSpace Space{ 0.5, 4 };

/** 10 m on each side, with the origin in the middle. */
constexpr CellBox Area{ CellCoord{ -10, -10, -10 }, CellCoord{ 9, 9, 9 } };

constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
constexpr double Infinity = std::numeric_limits<double>::infinity();

/** The faces of the corners that MakeCorners gives, in mixed windings. */
constexpr std::array<int32_t, 36> BoxTriangles{
    0,
    2,
    1,
    1,
    2,
    3, // -Z
    4,
    5,
    6,
    5,
    6,
    7, // +Z
    0,
    1,
    4,
    1,
    5,
    4, // -Y
    2,
    3,
    6,
    3,
    6,
    7, // +Y
    0,
    2,
    4,
    2,
    6,
    4, // -X
    1,
    3,
    5,
    3,
    5,
    7, // +X
};

/** The corners of a box with the given half sizes, turned by the angles (radians) around Z and then around X. */
std::vector<WorldPos> MakeCorners(const WorldPos& center, const WorldPos& halfSize, double angleZ = 0.0, double angleX = 0.0)
{
    std::vector<WorldPos> corners;
    for (int32_t i = 0; i < 8; ++i)
    {
        const double x = (i & 1) != 0 ? halfSize.X : -halfSize.X;
        const double y = (i & 2) != 0 ? halfSize.Y : -halfSize.Y;
        const double z = (i & 4) != 0 ? halfSize.Z : -halfSize.Z;
        const double turnedX = angleZ != 0.0 ? x * std::cos(angleZ) - y * std::sin(angleZ) : x;
        const double turnedY = angleZ != 0.0 ? x * std::sin(angleZ) + y * std::cos(angleZ) : y;
        corners.push_back(center
            + WorldPos{
                turnedX,
                angleX != 0.0 ? turnedY * std::cos(angleX) - z * std::sin(angleX) : turnedY,
                angleX != 0.0 ? turnedY * std::sin(angleX) + z * std::cos(angleX) : z,
            });
    }
    return corners;
}

/** The cells of the rows, in their order. Also checks that each row is a row inside the area. */
template <class Shape>
std::vector<CellCoord> CellsInShape(const Shape& shape, ShapeCoverage coverage, const CellBox& area = Area)
{
    std::vector<CellCoord> cells;
    const ValidationResult result = ForEachCellRowInShape(Space, shape, coverage, area, [&](const CellBox& row) {
        REQUIRE(row.Min.Y == row.Max.Y);
        REQUIRE(row.Min.Z == row.Max.Z);
        REQUIRE(row.Min.X <= row.Max.X);
        REQUIRE((row.Min.X >= area.Min.X && row.Max.X <= area.Max.X));
        REQUIRE((row.Min.Y >= area.Min.Y && row.Max.Y <= area.Max.Y));
        REQUIRE((row.Min.Z >= area.Min.Z && row.Max.Z <= area.Max.Z));
        // int64_t, since the last cell can be the largest int32_t
        for (int64_t x = row.Min.X; x <= row.Max.X; ++x)
        {
            cells.push_back(CellCoord{ static_cast<int32_t>(x), row.Min.Y, row.Min.Z });
        }
    });
    REQUIRE(result.IsSuccess());
    return cells;
}

/** The cells of the area that the test is true for, in the order of the rows. */
std::vector<CellCoord> CellsWhere(const std::function<bool(const WorldPos& center)>& test)
{
    std::vector<CellCoord> cells;
    for (int32_t z = Area.Min.Z; z <= Area.Max.Z; ++z)
    {
        for (int32_t y = Area.Min.Y; y <= Area.Max.Y; ++y)
        {
            for (int32_t x = Area.Min.X; x <= Area.Max.X; ++x)
            {
                const CellCoord cell{ x, y, z };
                if (test(CellToWorldCenter(Space, cell)))
                {
                    cells.push_back(cell);
                }
            }
        }
    }
    return cells;
}

std::vector<CellCoord> CellsOfBox(const CellBox& box)
{
    return CellsWhere([&box](const WorldPos& center) {
        const CellCoord cell = WorldToCell(Space, center);
        return cell.X >= box.Min.X && cell.X <= box.Max.X && cell.Y >= box.Min.Y && cell.Y <= box.Max.Y && cell.Z >= box.Min.Z && cell.Z <= box.Max.Z;
    });
}

double Distance(const WorldPos& a, const WorldPos& b)
{
    const WorldPos d = b - a;
    return std::sqrt(Dot(d, d));
}

double DistanceToSegment(const WorldPos& pos, const WorldPos& start, const WorldPos& end)
{
    const WorldPos axis = end - start;
    const WorldPos offset = pos - start;
    const double squaredLength = Dot(axis, axis);
    const double t = squaredLength > 0.0 ? std::clamp(Dot(offset, axis) / squaredLength, 0.0, 1.0) : 0.0;
    return Distance(pos, start + WorldPos{ axis.X * t, axis.Y * t, axis.Z * t });
}

bool Contains(const std::vector<CellCoord>& cells, const CellCoord& cell)
{
    return std::find(cells.begin(), cells.end(), cell) != cells.end();
}
} // namespace

TEST_CASE("A box along the axes covers the same cells as WorldBoxToCells", "[core][shape-cells]")
{
    const WorldPos center{ 0.3, -1.2, 0.9 };
    const WorldPos halfSize{ 1.7, 0.8, 2.1 };
    const std::vector<WorldPos> corners = MakeCorners(center, halfSize);
    const fudo::core::Result<CellBox> expected = WorldBoxToCells(Space, center - halfSize, center + halfSize);
    REQUIRE(expected.HasValue());

    CHECK(CellsInShape(ConvexShape{ corners, BoxTriangles }, ShapeCoverage::CellCenters) == CellsOfBox(*expected));
}

TEST_CASE("A turned box covers the cells whose centers are in it", "[core][shape-cells]")
{
    const double angleZ = GENERATE(0.0, 0.4, 0.8, 2.5);
    const double angleX = GENERATE(0.0, 0.3, -1.1);
    const WorldPos center{ 0.13, -0.21, 0.37 };
    const WorldPos halfSize{ 2.9, 1.1, 0.7 };
    const std::vector<WorldPos> corners = MakeCorners(center, halfSize, angleZ, angleX);

    const std::vector<CellCoord> expected = CellsWhere([&](const WorldPos& pos) {
        // Turned back into the box
        const WorldPos d = pos - center;
        const double y = d.Y * std::cos(angleX) + d.Z * std::sin(angleX);
        const double z = -d.Y * std::sin(angleX) + d.Z * std::cos(angleX);
        const double localX = d.X * std::cos(angleZ) + y * std::sin(angleZ);
        const double localY = -d.X * std::sin(angleZ) + y * std::cos(angleZ);
        return std::abs(localX) <= halfSize.X && std::abs(localY) <= halfSize.Y && std::abs(z) <= halfSize.Z;
    });
    REQUIRE(!expected.empty());
    CHECK(CellsInShape(ConvexShape{ corners, BoxTriangles }, ShapeCoverage::CellCenters) == expected);
}

TEST_CASE("A mirrored box covers the same cells", "[core][shape-cells]")
{
    // Mirroring the half size gives the same corners in another order, so every winding is turned around
    const WorldPos center{ 0.1, 0.2, 0.3 };
    const std::vector<WorldPos> corners = MakeCorners(center, WorldPos{ 1.6, 0.9, 1.2 });
    const std::vector<WorldPos> mirrored = MakeCorners(center, WorldPos{ -1.6, 0.9, 1.2 });
    CHECK(CellsInShape(ConvexShape{ mirrored, BoxTriangles }, ShapeCoverage::CellCenters)
        == CellsInShape(ConvexShape{ corners, BoxTriangles }, ShapeCoverage::CellCenters));
}

TEST_CASE("TouchedCells does not cover the cells behind a boundary that the shape ends at", "[core][shape-cells]")
{
    const CellBox expected{ CellCoord{ -2, 0, 1 }, CellCoord{ 3, 1, 4 } };
    // A host that converts units can be off by a rounding error
    const double error = GENERATE(0.0, 1.0e-6, -1.0e-6);
    const WorldPos center{ 0.5, 0.5, 1.5 };
    const std::vector<WorldPos> corners = MakeCorners(center, WorldPos{ 1.5 + error, 0.5 + error, 1.0 + error });
    const ConvexShape shape{ corners, BoxTriangles };

    CHECK(CellsInShape(shape, ShapeCoverage::TouchedCells) == CellsOfBox(expected));
    CHECK(CellsInShape(shape, ShapeCoverage::CellCenters) == CellsOfBox(expected));
}

TEST_CASE("A wall thinner than a cell is only covered without holes by TouchedCells", "[core][shape-cells]")
{
    SECTION("Along the axes, between two cell centers")
    {
        const std::vector<WorldPos> corners = MakeCorners(WorldPos{ 0.0, 0.1, 0.0 }, WorldPos{ 2.0, 0.05, 1.0 });
        const ConvexShape wall{ corners, BoxTriangles };
        CHECK(CellsInShape(wall, ShapeCoverage::CellCenters).empty());
        CHECK(CellsInShape(wall, ShapeCoverage::TouchedCells) == CellsOfBox(CellBox{ CellCoord{ -4, 0, -2 }, CellCoord{ 3, 0, 1 } }));
    }

    SECTION("Turned")
    {
        const double angle = GENERATE(0.2, 0.7, std::numbers::pi / 4.0, 1.3);
        const WorldPos center{ 0.07, 0.11, 0.0 };
        const std::vector<WorldPos> corners = MakeCorners(center, WorldPos{ 4.0, 0.02, 1.0 }, angle);
        const std::vector<CellCoord> cells = CellsInShape(ConvexShape{ corners, BoxTriangles }, ShapeCoverage::TouchedCells);
        for (double along = -4.0; along <= 4.0; along += 0.01)
        {
            const WorldPos pos = center + WorldPos{ along * std::cos(angle), along * std::sin(angle), 0.0 };
            REQUIRE(Contains(cells, WorldToCell(Space, pos)));
        }
    }
}

TEST_CASE("A sphere and a capsule cover the cells whose centers are within their radius", "[core][shape-cells]")
{
    const CapsuleShape shape = GENERATE(CapsuleShape{ { 0.1, 0.2, -0.3 }, { 0.1, 0.2, -0.3 }, 2.3 }, // A sphere
        CapsuleShape{ { -2.1, 0.2, 0.3 }, { 2.2, 0.2, 0.3 }, 1.2 },                                  // Along the rows
        CapsuleShape{ { 0.1, 0.2, -2.0 }, { 0.1, 0.2, 2.1 }, 1.4 },                                  // Upright
        CapsuleShape{ { -2.1, -1.3, -2.0 }, { 2.4, 1.6, 1.1 }, 1.1 },
        CapsuleShape{ { 2.4, -1.6, 1.1 }, { -2.1, 1.3, -2.0 }, 0.6 });

    const std::vector<CellCoord> expected =
        CellsWhere([&shape](const WorldPos& pos) { return DistanceToSegment(pos, shape.Start, shape.End) <= shape.Radius; });
    REQUIRE(!expected.empty());
    CHECK(CellsInShape(shape, ShapeCoverage::CellCenters) == expected);
}

TEST_CASE("TouchedCells covers every cell that a thin capsule goes through", "[core][shape-cells]")
{
    const CapsuleShape shape{ { -3.1, -2.3, -2.0 }, { 3.4, 2.6, 1.1 }, 0.05 };
    const std::vector<CellCoord> cells = CellsInShape(shape, ShapeCoverage::TouchedCells);
    const WorldPos axis = shape.End - shape.Start;
    for (double t = 0.0; t <= 1.0; t += 0.001)
    {
        REQUIRE(Contains(cells, WorldToCell(Space, shape.Start + WorldPos{ axis.X * t, axis.Y * t, axis.Z * t })));
    }

    // No farther than the corner of a cell around the shape
    const double farthest = shape.Radius + std::sqrt(3.0) * Space.CellSize / 2.0;
    for (const CellCoord& cell : cells)
    {
        REQUIRE(DistanceToSegment(CellToWorldCenter(Space, cell), shape.Start, shape.End) <= farthest);
    }
}

TEST_CASE("A slope too small to see in one cell still moves the far end of a long shape", "[core][shape-cells]")
{
    const auto covers = [](const auto& shape, const CellCoord& cell) {
        return !CellsInShape(shape, ShapeCoverage::CellCenters, CellBox{ cell, cell }).empty();
    };

    SECTION("A thin capsule that only goes through the cell centers in its middle")
    {
        const CapsuleShape capsule{ WorldPos{ 0.0, 0.24975, 0.25 }, WorldPos{ 1.0e6, 0.25025, 0.25 }, 0.0001 };
        CHECK(covers(capsule, CellCoord{ 1000000, 0, 0 }));
        CHECK_FALSE(covers(capsule, CellCoord{ 100000, 0, 0 }));
        CHECK_FALSE(covers(capsule, CellCoord{ 1900000, 0, 0 }));
    }

    SECTION("A convex shape whose top rises above the cell centers in its middle")
    {
        constexpr double Length = 1.0e6;
        const std::vector<WorldPos> corners{
            WorldPos{ 0.0, -1.0, 0.0 },
            WorldPos{ Length, -1.0, 0.0 },
            WorldPos{ 0.0, 0.2498, 0.0 },
            WorldPos{ Length, 0.2502, 0.0 },
            WorldPos{ 0.0, -1.0, 1.0 },
            WorldPos{ Length, -1.0, 1.0 },
            WorldPos{ 0.0, 0.2498, 1.0 },
            WorldPos{ Length, 0.2502, 1.0 },
        };
        const ConvexShape shape{ corners, BoxTriangles };
        CHECK_FALSE(covers(shape, CellCoord{ 900000, 0, 0 }));
        CHECK(covers(shape, CellCoord{ 1100000, 0, 0 }));
    }
}

TEST_CASE("The radius still counts in a capsule of any length", "[core][shape-cells]")
{
    const WorldPos start{ 0.0, 0.0, 0.25 };
    const WorldPos end{ 6.0e8, 8.0e8, 0.25 };
    // Its center is 0.05 m from the segment
    const CellCoord cell{ 600000000, 800000000, 0 };
    const CellBox area{ cell, cell };
    CHECK(CellsInShape(CapsuleShape{ start, end, 0.1 }, ShapeCoverage::CellCenters, area) == std::vector<CellCoord>{ cell });
    CHECK(CellsInShape(CapsuleShape{ start, end, 0.01 }, ShapeCoverage::CellCenters, area).empty());
}

TEST_CASE("Only the cells inside the area are given", "[core][shape-cells]")
{
    const std::vector<WorldPos> corners = MakeCorners(WorldPos{ 0.0, 0.0, 0.0 }, WorldPos{ 1.0e11, 1.0e11, 1.0e11 }, 0.5, 0.5);
    const ConvexShape huge{ corners, BoxTriangles };

    SECTION("A shape that reaches beyond the range of cell coordinates fills the area")
    {
        CHECK(CellsInShape(huge, ShapeCoverage::CellCenters) == CellsOfBox(Area));
    }

    SECTION("An area at the end of the range of cell coordinates")
    {
        const CellCoord last{ INT32_MAX, INT32_MAX, INT32_MAX };
        CHECK(CellsInShape(huge, ShapeCoverage::CellCenters, CellBox{ last, last }) == std::vector<CellCoord>{ last });
    }

    SECTION("A shape outside the area, and an empty area")
    {
        const CapsuleShape outside{ { 20.0, 0.0, 0.0 }, { 30.0, 0.0, 0.0 }, 1.0 };
        CHECK(CellsInShape(outside, ShapeCoverage::TouchedCells).empty());
        CHECK(CellsInShape(huge, ShapeCoverage::TouchedCells, fudo::core::EmptyCellBox).empty());
    }
}

TEST_CASE("Shapes that cannot be used are rejected", "[core][shape-cells]")
{
    const auto getError = [](const auto& shape) {
        const ValidationResult result = ForEachCellRowInShape(Space, shape, ShapeCoverage::TouchedCells, Area, [](const CellBox&) { FAIL(); });
        REQUIRE(result.HasError());
        return result.GetError().Code;
    };
    std::vector<WorldPos> corners = MakeCorners(WorldPos{}, WorldPos{ 1.0, 1.0, 1.0 });

    SECTION("No vertices or triangles")
    {
        CHECK(getError(ConvexShape{}) == ErrorCode::InvalidArgument);
        CHECK(getError(ConvexShape{ corners, {} }) == ErrorCode::InvalidArgument);
    }

    SECTION("A triangle without three vertices that exist")
    {
        const std::vector<int32_t> twoIndices{ 0, 1 };
        const std::vector<int32_t> tooLarge{ 0, 1, 8 };
        const std::vector<int32_t> negative{ 0, 1, -1 };
        CHECK(getError(ConvexShape{ corners, twoIndices }) == ErrorCode::InvalidArgument);
        CHECK(getError(ConvexShape{ corners, tooLarge }) == ErrorCode::InvalidArgument);
        CHECK(getError(ConvexShape{ corners, negative }) == ErrorCode::InvalidArgument);
    }

    SECTION("A flat shape")
    {
        const std::vector<WorldPos> flat = MakeCorners(WorldPos{ 0.1, 0.2, 0.3 }, WorldPos{ 1.0, 1.0, 0.0 }, 0.3, 0.4);
        CHECK(getError(ConvexShape{ flat, BoxTriangles }) == ErrorCode::InvalidArgument);
    }

    SECTION("A position that is not finite or too far away")
    {
        const double bad = GENERATE(NaN, Infinity, -Infinity, 2.0 * MaxShapeCoordinate);
        corners[3].Y = bad;
        CHECK(getError(ConvexShape{ corners, BoxTriangles }) == ErrorCode::OutOfRange);
        CHECK(getError(CapsuleShape{ WorldPos{ 0.0, 0.0, bad }, WorldPos{}, 1.0 }) == ErrorCode::OutOfRange);
        CHECK(getError(CapsuleShape{ WorldPos{}, WorldPos{ bad, 0.0, 0.0 }, 1.0 }) == ErrorCode::OutOfRange);
    }

    SECTION("A radius that is not more than 0, or too large")
    {
        const double radius = GENERATE(0.0, -1.0, NaN, Infinity, 2.0 * MaxShapeCoordinate);
        CHECK(getError(CapsuleShape{ WorldPos{}, WorldPos{ 1.0, 0.0, 0.0 }, radius }) == ErrorCode::InvalidArgument);
    }
}

TEST_CASE("Ground given as heights fills each column up to its height", "[core][shape-cells]")
{
    constexpr CellBox GroundArea{ CellCoord{ -1, 2, 0 }, CellCoord{ 1, 3, 3 } };
    const std::vector<double> heights{
        0.25, // The center of the lowest cell
        1.0,  // The top of the second cell
        1.2,  // Below the center of the third cell
        NoGroundHeight,
        -5.0,     // Below the area
        Infinity, // Above the area
    };
    std::vector<CellBox> columns;
    const ValidationResult result =
        ForEachCellColumnInGround(Space, GroundArea, heights, [&columns](const CellBox& column) { columns.push_back(column); });
    REQUIRE(result.IsSuccess());

    REQUIRE(columns.size() == 4);
    CHECK(columns[0].Min == CellCoord{ -1, 2, 0 });
    CHECK(columns[0].Max == CellCoord{ -1, 2, 0 });
    CHECK(columns[1].Min == CellCoord{ 0, 2, 0 });
    CHECK(columns[1].Max == CellCoord{ 0, 2, 1 });
    CHECK(columns[2].Min == CellCoord{ 1, 2, 0 });
    CHECK(columns[2].Max == CellCoord{ 1, 2, 1 });
    CHECK(columns[3].Min == CellCoord{ 1, 3, 0 });
    CHECK(columns[3].Max == CellCoord{ 1, 3, 3 });
}

TEST_CASE("Ground given as heights needs one height for each column", "[core][shape-cells]")
{
    const auto fill = [](const CellBox& area, const std::vector<double>& heights) {
        return ForEachCellColumnInGround(Space, area, heights, [](const CellBox&) { FAIL(); });
    };
    constexpr CellBox TwoByTwo{ CellCoord{ 0, 0, 0 }, CellCoord{ 1, 1, 0 } };
    constexpr CellBox Everywhere{ CellCoord{ INT32_MIN, INT32_MIN, 0 }, CellCoord{ INT32_MAX, INT32_MAX, 0 } };

    for (const std::size_t count : { std::size_t{ 0 }, std::size_t{ 2 }, std::size_t{ 3 }, std::size_t{ 5 }, std::size_t{ 8 } })
    {
        const ValidationResult result = fill(TwoByTwo, std::vector<double>(count, 0.0));
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    }
    CHECK(fill(Everywhere, {}).HasError());
    CHECK(fill(fudo::core::EmptyCellBox, {}).IsSuccess());
    CHECK(fill(fudo::core::EmptyCellBox, { 1.0 }).HasError());
}
