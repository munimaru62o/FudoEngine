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
#include <optional>
#include <tuple>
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

// clang-format would put each number on its own line
// clang-format off
/** The faces of the corners that MakeCorners gives, two triangles per line, in mixed windings. */
constexpr std::array<int32_t, 36> BoxTriangles{
    0, 2, 1,  1, 2, 3, // -Z
    4, 5, 6,  5, 6, 7, // +Z
    0, 1, 4,  1, 5, 4, // -Y
    2, 3, 6,  3, 6, 7, // +Y
    0, 2, 4,  2, 6, 4, // -X
    1, 3, 5,  3, 5, 7, // +X
};
// clang-format on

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

/** The part of the ignored overlap of a cell (see ShapeCoverage::TouchedCells). */
constexpr double IgnoredOverlap = Space.CellSize / 1024.0;

/**
 * @struct Column
 * @brief A column given by ForEachCellColumnInShape or ForEachCellColumnInGround.
 */
struct Column
{
    CellBox Cells;
    double Top = 0.0;
};

/** The columns, in their order. Also checks that each column is a column inside the area, with its top in its highest cell. */
template <class Visit>
std::vector<Column> GetColumns(const CellBox& area, Visit visit)
{
    std::vector<Column> columns;
    const ValidationResult result = visit([&](const CellBox& cells, double top) {
        REQUIRE(cells.Min.X == cells.Max.X);
        REQUIRE(cells.Min.Y == cells.Max.Y);
        REQUIRE(cells.Min.Z <= cells.Max.Z);
        REQUIRE((cells.Min.X >= area.Min.X && cells.Max.X <= area.Max.X));
        REQUIRE((cells.Min.Y >= area.Min.Y && cells.Max.Y <= area.Max.Y));
        REQUIRE((cells.Min.Z >= area.Min.Z && cells.Max.Z <= area.Max.Z));
        const double highestBottom = CellToWorld(Space, cells.Max).Z;
        REQUIRE(top >= highestBottom);
        REQUIRE(top <= highestBottom + Space.CellSize);
        columns.push_back(Column{ cells, top });
    });
    REQUIRE(result.IsSuccess());
    return columns;
}

template <class Shape>
std::vector<Column> ColumnsInShape(const Shape& shape, ShapeCoverage coverage, const CellBox& area = Area)
{
    return GetColumns(area, [&](const auto& fn) { return ForEachCellColumnInShape(Space, shape, coverage, area, fn); });
}

/** The cells of columns, in the order of Z, then Y, then X. */
std::vector<CellCoord> CellsOfColumns(const std::vector<Column>& columns)
{
    std::vector<CellCoord> cells;
    for (const Column& column : columns)
    {
        // int64_t, since the last cell can be the largest int32_t
        for (int64_t z = column.Cells.Min.Z; z <= column.Cells.Max.Z; ++z)
        {
            cells.push_back(CellCoord{ column.Cells.Min.X, column.Cells.Min.Y, static_cast<int32_t>(z) });
        }
    }
    std::sort(cells.begin(), cells.end(), [](const CellCoord& a, const CellCoord& b) { return std::tie(a.Z, a.Y, a.X) < std::tie(b.Z, b.Y, b.X); });
    return cells;
}

template <class Shape>
std::vector<CellCoord> CellsInShape(const Shape& shape, ShapeCoverage coverage, const CellBox& area = Area)
{
    return CellsOfColumns(ColumnsInShape(shape, coverage, area));
}

/**
 * @struct Solid
 * @brief The part of a column that is in a shape (m).
 */
struct Solid
{
    double Min = 0.0;
    double Max = 0.0;
};

/**
 * The cells of the area whose columns have a solid at their centers, and that the solid reaches into (as the shape functions take them),
 * in the order of Z, then Y, then X.
 */
std::vector<CellCoord> CellsOfSolids(const std::function<std::optional<Solid>(double x, double y)>& getSolid)
{
    std::vector<CellCoord> cells;
    ForEachCellInBox(Area, [&](const CellCoord& cell) {
        const WorldPos center = CellToWorldCenter(Space, cell);
        const std::optional<Solid> solid = getSolid(center.X, center.Y);
        const double bottom = CellToWorld(Space, cell).Z;
        if (solid.has_value() && solid->Max > bottom + IgnoredOverlap && solid->Min < bottom + Space.CellSize - IgnoredOverlap)
        {
            cells.push_back(cell);
        }
    });
    return cells;
}

/** The cells of the area that the test is true for, in the order of Z, then Y, then X. */
std::vector<CellCoord> CellsWhere(const std::function<bool(const WorldPos& center)>& test)
{
    std::vector<CellCoord> cells;
    ForEachCellInBox(Area, [&](const CellCoord& cell) {
        if (test(CellToWorldCenter(Space, cell)))
        {
            cells.push_back(cell);
        }
    });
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

/**
 * The part of the line along Z at x and y within a distance of a segment, found by bisection.
 * std::nullopt if the line does not come that close.
 */
std::optional<Solid> FindSolidNearSegment(double x, double y, const WorldPos& start, const WorldPos& end, double radius)
{
    const auto distanceAt = [&](double z) { return DistanceToSegment(WorldPos{ x, y, z }, start, end); };
    // The distance is convex along the line, so its lowest point is found by narrowing a range around it
    double low = std::min(start.Z, end.Z) - radius;
    double high = std::max(start.Z, end.Z) + radius;
    for (int32_t i = 0; i < 200; ++i)
    {
        const double a = low + (high - low) / 3.0;
        const double b = high - (high - low) / 3.0;
        if (distanceAt(a) < distanceAt(b))
        {
            high = b;
        }
        else
        {
            low = a;
        }
    }
    const double closest = (low + high) / 2.0;
    if (distanceAt(closest) > radius)
    {
        return std::nullopt;
    }
    const auto findEdge = [&](double inside, double outside) {
        for (int32_t i = 0; i < 200; ++i)
        {
            const double middle = (inside + outside) / 2.0;
            if (distanceAt(middle) <= radius)
            {
                inside = middle;
            }
            else
            {
                outside = middle;
            }
        }
        return inside;
    };
    // Outside the box around the shape, so the ends are always found, also where the distance stays the same along the line
    return Solid{ findEdge(closest, std::min(start.Z, end.Z) - radius - 1.0), findEdge(closest, std::max(start.Z, end.Z) + radius + 1.0) };
}

/** The part of the line along Z at x and y in a box turned like MakeCorners turns it, or std::nullopt. */
std::optional<Solid> FindSolidInBox(double x, double y, const WorldPos& center, const WorldPos& halfSize, double angleZ, double angleX)
{
    // The box in its own coordinates, which change linearly along the line
    const auto toBox = [&](double z) {
        const WorldPos d = WorldPos{ x, y, z } - center;
        const double turnedY = d.Y * std::cos(angleX) + d.Z * std::sin(angleX);
        const double localZ = -d.Y * std::sin(angleX) + d.Z * std::cos(angleX);
        return WorldPos{ d.X * std::cos(angleZ) + turnedY * std::sin(angleZ), -d.X * std::sin(angleZ) + turnedY * std::cos(angleZ), localZ };
    };
    const WorldPos atZero = toBox(0.0);
    const WorldPos slope = toBox(1.0) - atZero;
    Solid solid{ -Infinity, Infinity };
    const auto limit = [&solid](double value, double rate, double half) {
        if (rate == 0.0)
        {
            if (std::abs(value) > half)
            {
                solid = Solid{ Infinity, -Infinity };
            }
            return;
        }
        const double a = (-half - value) / rate;
        const double b = (half - value) / rate;
        solid.Min = std::max(solid.Min, std::min(a, b));
        solid.Max = std::min(solid.Max, std::max(a, b));
    };
    limit(atZero.X, slope.X, halfSize.X);
    limit(atZero.Y, slope.Y, halfSize.Y);
    limit(atZero.Z, slope.Z, halfSize.Z);
    return solid.Min <= solid.Max ? std::optional<Solid>(solid) : std::nullopt;
}

bool Contains(const std::vector<CellCoord>& cells, const CellCoord& cell)
{
    return std::find(cells.begin(), cells.end(), cell) != cells.end();
}
} // namespace

TEST_CASE("A box along the axes covers the columns of WorldBoxToCells, and every cell it reaches into", "[core][shape-cells]")
{
    const WorldPos center{ 0.3, -1.2, 0.9 };
    const WorldPos halfSize{ 1.7, 0.8, 2.1 };
    const std::vector<WorldPos> corners = MakeCorners(center, halfSize);
    const fudo::core::Result<CellBox> centers = WorldBoxToCells(Space, center - halfSize, center + halfSize);
    REQUIRE(centers.HasValue());

    // From -1.2 m to 3.0 m: the cell from -1.5 m is reached into, and the cell from 3.0 m is not
    const CellBox expected{ CellCoord{ centers->Min.X, centers->Min.Y, -3 }, CellCoord{ centers->Max.X, centers->Max.Y, 5 } };
    const std::vector<Column> columns = ColumnsInShape(ConvexShape{ corners, BoxTriangles }, ShapeCoverage::CellCenters);
    CHECK(CellsOfColumns(columns) == CellsOfBox(expected));
    for (const Column& column : columns)
    {
        CHECK(column.Top == center.Z + halfSize.Z);
    }
}

TEST_CASE("A turned box covers the columns whose centers are in it, and the cells it reaches into there", "[core][shape-cells]")
{
    const double angleZ = GENERATE(0.0, 0.4, 0.8, 2.5);
    const double angleX = GENERATE(0.0, 0.3, -1.1);
    const WorldPos center{ 0.13, -0.21, 0.37 };
    const WorldPos halfSize{ 2.9, 1.1, 0.7 };
    const std::vector<WorldPos> corners = MakeCorners(center, halfSize, angleZ, angleX);

    const auto getSolid = [&](double x, double y) { return FindSolidInBox(x, y, center, halfSize, angleZ, angleX); };
    const std::vector<CellCoord> expected = CellsOfSolids(getSolid);
    REQUIRE(!expected.empty());
    const std::vector<Column> columns = ColumnsInShape(ConvexShape{ corners, BoxTriangles }, ShapeCoverage::CellCenters);
    CHECK(CellsOfColumns(columns) == expected);

    // The top is the top of the box at the center of the column
    for (const Column& column : columns)
    {
        const WorldPos columnCenter = CellToWorldCenter(Space, column.Cells.Max);
        CHECK(std::abs(column.Top - getSolid(columnCenter.X, columnCenter.Y)->Max) < 1.0e-9);
    }
}

TEST_CASE("A mirrored box covers the same cells", "[core][shape-cells]")
{
    // Mirroring the half size gives the same corners in another order, so every winding is turned around
    const WorldPos center{ 0.1, 0.2, 0.3 };
    const std::vector<WorldPos> corners = MakeCorners(center, WorldPos{ 1.6, 0.9, 1.2 });
    const std::vector<WorldPos> mirrored = MakeCorners(center, WorldPos{ -1.6, 0.9, 1.2 });
    const std::vector<Column> columns = ColumnsInShape(ConvexShape{ corners, BoxTriangles }, ShapeCoverage::CellCenters);
    const std::vector<Column> mirroredColumns = ColumnsInShape(ConvexShape{ mirrored, BoxTriangles }, ShapeCoverage::CellCenters);
    REQUIRE(mirroredColumns.size() == columns.size());
    for (std::size_t i = 0; i < columns.size(); ++i)
    {
        CHECK(mirroredColumns[i].Cells.Min == columns[i].Cells.Min);
        CHECK(mirroredColumns[i].Cells.Max == columns[i].Cells.Max);
        CHECK(mirroredColumns[i].Top == columns[i].Top);
    }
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

TEST_CASE("ByThickness keeps the size of a thick shape and covers a thin one without holes", "[core][shape-cells]")
{
    const auto checkSameAs = [](const auto& shape, ShapeCoverage expected) {
        const std::vector<CellCoord> cells = CellsInShape(shape, ShapeCoverage::ByThickness);
        REQUIRE(!cells.empty());
        CHECK(cells == CellsInShape(shape, expected));
        // Otherwise the shape does not tell the two apart
        CHECK(CellsInShape(shape, ShapeCoverage::CellCenters) != CellsInShape(shape, ShapeCoverage::TouchedCells));
    };
    const auto checkBox = [&](const WorldPos& halfSize, double angleZ, double angleX, ShapeCoverage expected) {
        const std::vector<WorldPos> corners = MakeCorners(WorldPos{ 0.03, 0.07, 0.1 }, halfSize, angleZ, angleX);
        checkSameAs(ConvexShape{ corners, BoxTriangles }, expected);
    };
    constexpr double Half = Space.CellSize / 2.0;

    SECTION("Upright walls")
    {
        const double angle = GENERATE(0.0, 0.3, std::numbers::pi / 4.0);
        checkBox(WorldPos{ 2.1, Half * 1.1, 1.0 }, angle, 0.0, ShapeCoverage::CellCenters);
        checkBox(WorldPos{ 2.1, Half * 0.9, 1.0 }, angle, 0.0, ShapeCoverage::TouchedCells);
    }

    SECTION("A thin wall that leans is thin, even if it is wide seen from above")
    {
        checkBox(WorldPos{ 2.1, 0.05, 2.0 }, 0.0, 0.5, ShapeCoverage::TouchedCells);
    }

    SECTION("A thin floor is thick, also with a slight slope")
    {
        const double angle = GENERATE(0.0, 0.05);
        checkBox(WorldPos{ 2.1, 1.6, 0.05 }, 0.0, angle, ShapeCoverage::CellCenters);
    }

    SECTION("Spheres and capsules")
    {
        const WorldPos center{ 0.03, 0.07, 0.1 };
        const WorldPos end = GENERATE(WorldPos{ 0.03, 0.07, 0.1 }, WorldPos{ 1.4, 1.1, 0.9 });
        checkSameAs(CapsuleShape{ center, end, Half * 1.4 }, ShapeCoverage::CellCenters);
        checkSameAs(CapsuleShape{ center, end, Half * 0.9 }, ShapeCoverage::TouchedCells);
    }
}

TEST_CASE("There is no way through a wall captured by its thickness", "[core][shape-cells]")
{
    // Around one cell, where the coverage changes, and far from it. Also exactly one cell, with a center on each face
    const double relativeThickness = GENERATE(0.1, 0.99, 0.998, 1.0, 1.001, 1.5);
    const double thickness = Space.CellSize * relativeThickness;
    const double angleZ = GENERATE(0.0, 0.2, std::numbers::pi / 4.0, 1.3);
    const double angleX = GENERATE(0.0, 0.3);
    const double offset = GENERATE(0.0, 0.11, 0.25, 0.25 + 1.0e-9);
    CAPTURE(relativeThickness, angleZ, angleX, offset);
    if (relativeThickness < 0.5 && angleX != 0.0)
    {
        // A thin wall that leans can have openings (see ShapeCoverage::TouchedCells)
        return;
    }

    // The wall goes through the whole area, turned around Z last, so it splits the area into two sides
    const WorldPos halfSize{ 20.0, thickness / 2.0, 20.0 };
    std::vector<WorldPos> corners = MakeCorners(WorldPos{}, halfSize, 0.0, angleX);
    for (WorldPos& corner : corners)
    {
        corner = WorldPos{
            corner.X * std::cos(angleZ) - corner.Y * std::sin(angleZ),
            corner.X * std::sin(angleZ) + corner.Y * std::cos(angleZ) + offset,
            corner.Z,
        };
    }
    std::vector<CellCoord> cells = CellsInShape(ConvexShape{ corners, BoxTriangles }, ShapeCoverage::ByThickness);
    const auto isLess = [](const CellCoord& a, const CellCoord& b) { return std::tie(a.Z, a.Y, a.X) < std::tie(b.Z, b.Y, b.X); };
    const auto isFilled = [&](const CellCoord& cell) { return std::binary_search(cells.begin(), cells.end(), cell, isLess); };

    // Which side of the middle of the wall a cell is on. The distance is measured horizontally, across the wall
    const auto isBehind = [&](const CellCoord& cell) {
        const WorldPos center = CellToWorldCenter(Space, cell);
        return -center.X * std::sin(angleZ) + (center.Y - offset) * std::cos(angleZ) + center.Z * std::tan(angleX) > 0.0;
    };
    int32_t openCount = 0;
    ForEachCellInBox(Area, [&](const CellCoord& cell) {
        // The water and the wind go through the faces between cells
        for (const CellCoord& next : { CellCoord{ cell.X + 1, cell.Y, cell.Z }, CellCoord{ cell.X, cell.Y + 1, cell.Z } })
        {
            const bool isInArea = next.X <= Area.Max.X && next.Y <= Area.Max.Y;
            openCount += isInArea && isBehind(cell) != isBehind(next) && !isFilled(cell) && !isFilled(next) ? 1 : 0;
        }
    });
    CHECK(openCount == 0);
}

TEST_CASE(
    "A sphere and a capsule cover the columns whose centers are within their radius, and the cells they reach into there", "[core][shape-cells]")
{
    const CapsuleShape shape = GENERATE(CapsuleShape{ { 0.1, 0.2, -0.3 }, { 0.1, 0.2, -0.3 }, 2.3 }, // A sphere
        CapsuleShape{ { -2.1, 0.2, 0.3 }, { 2.2, 0.2, 0.3 }, 1.2 },                                  // Along the rows
        CapsuleShape{ { 0.1, 0.2, -2.0 }, { 0.1, 0.2, 2.1 }, 1.4 },                                  // Upright
        CapsuleShape{ { -2.1, -1.3, -2.0 }, { 2.4, 1.6, 1.1 }, 1.1 },
        CapsuleShape{ { 2.4, -1.6, 1.1 }, { -2.1, 1.3, -2.0 }, 0.6 });

    const auto getSolid = [&shape](double x, double y) { return FindSolidNearSegment(x, y, shape.Start, shape.End, shape.Radius); };
    const std::vector<CellCoord> expected = CellsOfSolids(getSolid);
    REQUIRE(!expected.empty());
    const std::vector<Column> columns = ColumnsInShape(shape, ShapeCoverage::CellCenters);
    CHECK(CellsOfColumns(columns) == expected);

    // The top is the top of the shape at the center of the column
    for (const Column& column : columns)
    {
        const WorldPos columnCenter = CellToWorldCenter(Space, column.Cells.Max);
        CHECK(std::abs(column.Top - getSolid(columnCenter.X, columnCenter.Y)->Max) < 1.0e-9);
    }
}

TEST_CASE("TouchedCells covers every column that a thin capsule goes over", "[core][shape-cells]")
{
    const CapsuleShape shape{ { -3.1, -2.3, -2.0 }, { 3.4, 2.6, 1.1 }, 0.05 };
    const std::vector<CellCoord> cells = CellsInShape(shape, ShapeCoverage::TouchedCells);
    const WorldPos axis = shape.End - shape.Start;
    for (double t = 0.0; t <= 1.0; t += 0.001)
    {
        const CellCoord onAxis = WorldToCell(Space, shape.Start + WorldPos{ axis.X * t, axis.Y * t, axis.Z * t });
        REQUIRE(std::any_of(cells.begin(), cells.end(), [&onAxis](const CellCoord& cell) { return cell.X == onAxis.X && cell.Y == onAxis.Y; }));
    }

    // No farther than the corner of a column around the shape (grown seen from above), and half a cell above or below it
    const double farthest = shape.Radius + (std::sqrt(2.0) + 1.0) * Space.CellSize / 2.0;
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

TEST_CASE("The top of a column is the height of the shape at its center, also with TouchedCells", "[core][shape-cells]")
{
    // A ramp that rises 1 m over 4 m along X, whose top at x is 0.25 * x + 1
    const std::vector<WorldPos> corners{
        WorldPos{ -4.0, -2.0, -1.0 },
        WorldPos{ 4.0, -2.0, -1.0 },
        WorldPos{ -4.0, 2.0, -1.0 },
        WorldPos{ 4.0, 2.0, -1.0 },
        WorldPos{ -4.0, -2.0, 0.0 },
        WorldPos{ 4.0, -2.0, 2.0 },
        WorldPos{ -4.0, 2.0, 0.0 },
        WorldPos{ 4.0, 2.0, 2.0 },
    };
    const ShapeCoverage coverage = GENERATE(ShapeCoverage::CellCenters, ShapeCoverage::TouchedCells);
    const std::vector<Column> columns = ColumnsInShape(ConvexShape{ corners, BoxTriangles }, coverage);
    REQUIRE(!columns.empty());
    for (const Column& column : columns)
    {
        const WorldPos columnCenter = CellToWorldCenter(Space, column.Cells.Max);
        if (std::abs(columnCenter.X) < 4.0 && std::abs(columnCenter.Y) < 2.0)
        {
            CAPTURE(columnCenter);
            CHECK(std::abs(column.Top - (0.25 * columnCenter.X + 1.0)) < 1.0e-9);
        }
    }
}

TEST_CASE("A column that a shape only reaches into from the side takes the top of the grown shape", "[core][shape-cells]")
{
    // A thin wall between the centers of two rows of columns, with a flat top
    const std::vector<WorldPos> corners = MakeCorners(WorldPos{ 0.0, 0.1, 0.4 }, WorldPos{ 2.0, 0.05, 1.3 });
    const std::vector<Column> columns = ColumnsInShape(ConvexShape{ corners, BoxTriangles }, ShapeCoverage::TouchedCells);
    REQUIRE(columns.size() == 8);
    for (const Column& column : columns)
    {
        CHECK(column.Cells.Min.Z == -2);
        CHECK(column.Cells.Max.Z == 3);
        CHECK(std::abs(column.Top - 1.7) < 1.0e-12);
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
        const ValidationResult result =
            ForEachCellColumnInShape(Space, shape, ShapeCoverage::TouchedCells, Area, [](const CellBox&, double) { FAIL(); });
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
        0.25,   // The middle of the lowest cell
        1.0,    // The top of the second cell
        1.0002, // Just above it, less than the part of a cell that is ignored
        1.2,    // Into the third cell
        NoGroundHeight,
        Infinity, // Above the area
    };
    const std::vector<Column> columns =
        GetColumns(GroundArea, [&](const auto& fn) { return ForEachCellColumnInGround(Space, GroundArea, heights, fn); });

    REQUIRE(columns.size() == 5);
    CHECK(columns[0].Cells.Min == CellCoord{ -1, 2, 0 });
    CHECK(columns[0].Cells.Max == CellCoord{ -1, 2, 0 });
    CHECK(columns[0].Top == 0.25);
    CHECK(columns[1].Cells.Min == CellCoord{ 0, 2, 0 });
    CHECK(columns[1].Cells.Max == CellCoord{ 0, 2, 1 });
    CHECK(columns[1].Top == 1.0);
    CHECK(columns[2].Cells.Min == CellCoord{ 1, 2, 0 });
    CHECK(columns[2].Cells.Max == CellCoord{ 1, 2, 1 });
    CHECK(columns[2].Top == 1.0); // The top of its highest cell
    CHECK(columns[3].Cells.Min == CellCoord{ -1, 3, 0 });
    CHECK(columns[3].Cells.Max == CellCoord{ -1, 3, 2 });
    CHECK(columns[3].Top == 1.2);
    CHECK(columns[4].Cells.Min == CellCoord{ 1, 3, 0 });
    CHECK(columns[4].Cells.Max == CellCoord{ 1, 3, 3 });
    CHECK(columns[4].Top == 2.0);
}

TEST_CASE("Ground below the area fills nothing", "[core][shape-cells]")
{
    constexpr CellBox GroundArea{ CellCoord{ 0, 0, 0 }, CellCoord{ 0, 0, 3 } };
    const double height = GENERATE(-5.0, 0.0, 0.0002);
    const std::vector<double> heights{ height };
    CHECK(GetColumns(GroundArea, [&](const auto& fn) { return ForEachCellColumnInGround(Space, GroundArea, heights, fn); }).empty());
}

TEST_CASE("Ground given as heights needs one height for each column", "[core][shape-cells]")
{
    const auto fill = [](const CellBox& area, const std::vector<double>& heights) {
        return ForEachCellColumnInGround(Space, area, heights, [](const CellBox&, double) { FAIL(); });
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
