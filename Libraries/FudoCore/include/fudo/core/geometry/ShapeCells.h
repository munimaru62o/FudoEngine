// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <vector>

#include "fudo/core/base/Assert.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"

namespace fudo::core
{
// Turns shapes (e.g. the collision of a host's scene) into the cells they cover.
// The cells are given as columns, each with the height of the shape's top in its highest cell,
// so a grid can be filled with them and tell how much of the highest cell is filled.

/**
 * @struct ConvexShape
 * @brief A solid convex shape with flat faces, e.g. a box or a convex hull.
 *
 * The host moves the vertices to their places in the world first, so any rotation and scale is fine, also a mirroring one.
 *
 * @note It only points to the arrays, which must stay valid while it is used.
 */
struct ConvexShape
{
    std::span<const WorldPos> Vertices;

    /**
     * The faces as triangles: three indices into Vertices for each, in either winding.
     * They must enclose the whole shape.
     */
    std::span<const int32_t> Triangles;
};

/**
 * @struct CapsuleShape
 * @brief Everything within Radius of the segment from Start to End. A sphere if both are the same.
 */
struct CapsuleShape
{
    WorldPos Start;
    WorldPos End;

    /** More than 0 (m). */
    double Radius = 0.0;
};

/**
 * @enum ShapeCoverage
 * @brief Which columns of cells count as covered by a shape, seen from above.
 *
 * Along a column, the cells are always the ones the shape reaches into (see ForEachCellColumnInShape),
 * so the coverage only decides the columns.
 */
enum class ShapeCoverage : uint8_t
{
    /**
     * The columns whose centers are in the shape, seen from above.
     * The closest to the real size, but a shape thinner than a cell can have holes or no cells at all.
     */
    CellCenters,

    /**
     * Every column that the shape reaches into, so even a thin wall has no holes.
     * The shape becomes up to one cell larger on each side, but not higher or lower.
     *
     * Reaching in by less than 1/1024 of a cell does not count,
     * so a shape that ends at a cell boundary does not cover the cells behind it because of rounding errors.
     *
     * @note Near slanted edges and round parts, it can include columns that the shape only comes close to,
     *       and their top can be up to about one cell too high (see ForEachCellColumnInShape).
     */
    TouchedCells,
};

/** The largest absolute value of a coordinate or radius of a shape (m), so nothing overflows in the calculation. */
inline constexpr double MaxShapeCoordinate = 1.0e12;

/** The height of the ground for a column without any (e.g. a hole in a landscape): below every cell, so no cell is filled. */
inline constexpr double NoGroundHeight = std::numeric_limits<double>::lowest();

namespace detail
{
/**
 * @struct Interval
 * @brief The positions from Min to Max on one axis (m). Empty if Min is above Max.
 */
struct Interval
{
    double Min = -std::numeric_limits<double>::infinity();
    double Max = std::numeric_limits<double>::infinity();
};

inline constexpr Interval EmptyInterval{ std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() };

[[nodiscard]] inline bool IsEmpty(const Interval& interval)
{
    return interval.Min > interval.Max;
}

[[nodiscard]] inline Interval Intersect(const Interval& a, const Interval& b)
{
    return Interval{ std::max(a.Min, b.Min), std::min(a.Max, b.Max) };
}

/** The x for which slope * x <= limit. */
[[nodiscard]] inline Interval SolveAtMost(double slope, double limit)
{
    // Only for exactly 0. Even a tiny slope matters at the far end of a long shape
    if (slope == 0.0)
    {
        return limit >= 0.0 ? Interval{} : EmptyInterval;
    }
    Interval interval;
    (slope > 0.0 ? interval.Max : interval.Min) = limit / slope;
    return interval;
}

/** The smallest interval with both. Either may be empty. */
[[nodiscard]] inline Interval Enclose(const Interval& a, const Interval& b)
{
    if (IsEmpty(a) || IsEmpty(b))
    {
        return IsEmpty(a) ? b : a;
    }
    return Interval{ std::min(a.Min, b.Min), std::max(a.Max, b.Max) };
}

/** False for NaN too. */
[[nodiscard]] inline bool IsInShapeRange(const WorldPos& pos)
{
    return std::abs(pos.X) <= MaxShapeCoordinate && std::abs(pos.Y) <= MaxShapeCoordinate && std::abs(pos.Z) <= MaxShapeCoordinate;
}

/**
 * @struct ShapeBounds
 * @brief The box around a shape (m).
 */
struct ShapeBounds
{
    Interval X;
    Interval Y;
    Interval Z;
};

/**
 * How far from its center a cell reaches for a coverage, along each axis (m).
 * A cell counts as covered if the shape has a point within this distance of its center on every axis.
 */
[[nodiscard]] inline double GetCellReach(double cellSize, ShapeCoverage coverage)
{
    // Far more than the rounding errors of a host that converts units or turns a shape,
    // and too little to matter for a terrain
    constexpr double IgnoredPart = 1.0 / 1024.0;
    return coverage == ShapeCoverage::TouchedCells ? cellSize * (0.5 - IgnoredPart) : 0.0;
}

/**
 * @struct ShapePlane
 * @brief The points p with Dot(Normal, p) <= Distance. Normal has the length 1.
 */
struct ShapePlane
{
    WorldPos Normal;
    double Distance = 0.0;

    /** How far the plane moves outward when the shape is grown by the reach of the cells. */
    double Reach = 0.0;
};

/**
 * @struct ConvexColumns
 * @brief A ConvexShape, to cut with columns of cells.
 */
struct ConvexColumns
{
    /** Grown by the reach of the cells along X and Y. */
    ShapeBounds Bounds;
    std::vector<ShapePlane> Planes;

    /** The part of the column along Z at x and y that is in the shape. */
    [[nodiscard]] Interval GetColumn(double x, double y) const { return GetColumn(x, y, 0.0); }

    /** The same in the shape grown by the reach of the cells, seen from above. */
    [[nodiscard]] Interval GetGrownColumn(double x, double y) const { return GetColumn(x, y, 1.0); }

  private:
    [[nodiscard]] Interval GetColumn(double x, double y, double reachScale) const
    {
        Interval column = Bounds.Z;
        for (const ShapePlane& plane : Planes)
        {
            const double distance = plane.Distance + plane.Reach * reachScale;
            column = Intersect(column, SolveAtMost(plane.Normal.Z, distance - plane.Normal.X * x - plane.Normal.Y * y));
        }
        return column;
    }
};

/**
 * @struct CapsuleColumns
 * @brief A CapsuleShape, to cut with columns of cells.
 */
struct CapsuleColumns
{
    /** Grown by the reach of the cells along X and Y. */
    ShapeBounds Bounds;
    WorldPos Start;
    WorldPos End;

    /** From Start to End, with the length 1. Zero for a sphere. */
    WorldPos Direction;
    double Length = 0.0;
    double Radius = 0.0;

    /**
     * The radius of the shape grown by the reach of the cells, seen from above: by the distance to a corner of a column's square.
     * It grows the shape up and down too, which Bounds.Z limits to the height of the shape.
     */
    double GrownRadius = 0.0;

    /** The part of the column along Z at x and y that is in the shape. */
    [[nodiscard]] Interval GetColumn(double x, double y) const { return GetColumn(x, y, Radius); }

    /** The same in the shape grown by the reach of the cells, seen from above. */
    [[nodiscard]] Interval GetGrownColumn(double x, double y) const { return GetColumn(x, y, GrownRadius); }

  private:
    [[nodiscard]] Interval GetColumn(double x, double y, double radius) const
    {
        if (Length <= 0.0)
        {
            // A sphere: both ends are the same
            return Intersect(Bounds.Z, GetSphereColumn(Start, radius, x, y));
        }
        // The column can leave through the round ends or the side between them.
        // A capsule is convex, so the interval around the parts in each is exactly the part in the capsule
        const Interval ends = Enclose(GetSphereColumn(Start, radius, x, y), GetSphereColumn(End, radius, x, y));
        return Intersect(Bounds.Z, Enclose(ends, GetSideColumn(radius, x, y)));
    }

    [[nodiscard]] static Interval GetSphereColumn(const WorldPos& center, double radius, double x, double y)
    {
        const double dx = x - center.X;
        const double dy = y - center.Y;
        const double squaredHalfColumn = radius * radius - dx * dx - dy * dy;
        if (squaredHalfColumn < 0.0)
        {
            return EmptyInterval;
        }
        const double halfColumn = std::sqrt(squaredHalfColumn);
        return Interval{ center.Z - halfColumn, center.Z + halfColumn };
    }

    /** The part in the cylinder between the planes through Start and End, which must not be the same. */
    [[nodiscard]] Interval GetSideColumn(double radius, double x, double y) const
    {
        // Positions on the column are counted from Start, so a column position z is `along + Direction.Z * z` along the axis
        const double dx = x - Start.X;
        const double dy = y - Start.Y;
        const double along = Direction.X * dx + Direction.Y * dy;

        // How fast a point that moves along the column gets away from the axis. 0 if they are parallel
        const double slope = std::sqrt(Direction.X * Direction.X + Direction.Y * Direction.Y);
        Interval cylinder;
        if (slope == 0.0)
        {
            cylinder = dx * dx + dy * dy <= radius * radius ? Interval{} : EmptyInterval;
        }
        else
        {
            // The column is in the cylinder for the same length on both sides of the point where it is closest to the axis.
            // Solving a quadratic equation for the ends would be shorter,
            // but its large squares cancel out in a long capsule, and the radius gets lost in their rounding errors
            const double closestDistance = (dy * Direction.X - dx * Direction.Y) / slope;
            const double squaredHalfChord = radius * radius - closestDistance * closestDistance;
            if (squaredHalfChord < 0.0)
            {
                return EmptyInterval;
            }
            const double closest = Direction.Z * along / (slope * slope);
            const double halfColumn = std::sqrt(squaredHalfChord) / slope;
            cylinder = Interval{ closest - halfColumn, closest + halfColumn };
        }
        const Interval betweenEnds = Intersect(SolveAtMost(-Direction.Z, along), SolveAtMost(Direction.Z, Length - along));
        const Interval side = Intersect(cylinder, betweenEnds);
        return IsEmpty(side) ? EmptyInterval : Interval{ Start.Z + side.Min, Start.Z + side.Max };
    }
};

[[nodiscard]] inline Result<ConvexColumns> MakeColumns(const ConvexShape& shape, double reach)
{
    if (shape.Vertices.empty() || shape.Triangles.size() % 3 != 0)
    {
        return MakeError(ErrorCode::InvalidArgument, "the convex shape needs vertices, and three indices for each triangle");
    }

    ConvexColumns columns;
    columns.Bounds = ShapeBounds{ EmptyInterval, EmptyInterval, EmptyInterval };
    WorldPos center;
    for (const WorldPos& vertex : shape.Vertices)
    {
        if (!IsInShapeRange(vertex))
        {
            return MakeError(ErrorCode::OutOfRange, "a vertex of the convex shape is outside MaxShapeCoordinate");
        }
        columns.Bounds.X = Enclose(columns.Bounds.X, Interval{ vertex.X, vertex.X });
        columns.Bounds.Y = Enclose(columns.Bounds.Y, Interval{ vertex.Y, vertex.Y });
        columns.Bounds.Z = Enclose(columns.Bounds.Z, Interval{ vertex.Z, vertex.Z });
        center = center + vertex;
    }
    const double vertexCount = static_cast<double>(shape.Vertices.size());
    center = WorldPos{ center.X / vertexCount, center.Y / vertexCount, center.Z / vertexCount };

    const double size = std::max({
        columns.Bounds.X.Max - columns.Bounds.X.Min,
        columns.Bounds.Y.Max - columns.Bounds.Y.Min,
        columns.Bounds.Z.Max - columns.Bounds.Z.Min,
    });
    // Relative to the size of the shape. Anything smaller cannot be told from a rounding error
    constexpr double MinRelativeArea = 1.0e-12;
    constexpr double MinRelativeThickness = 1.0e-9;

    columns.Planes.reserve(shape.Triangles.size() / 3);
    for (std::size_t i = 0; i < shape.Triangles.size(); i += 3)
    {
        WorldPos corners[3];
        for (std::size_t corner = 0; corner < 3; ++corner)
        {
            const int32_t vertex = shape.Triangles[i + corner];
            if (vertex < 0 || static_cast<std::size_t>(vertex) >= shape.Vertices.size())
            {
                return MakeError(ErrorCode::InvalidArgument, "a triangle of the convex shape uses a vertex that does not exist");
            }
            corners[corner] = shape.Vertices[static_cast<std::size_t>(vertex)];
        }

        const WorldPos cross = Cross(corners[1] - corners[0], corners[2] - corners[0]);
        const double length = std::sqrt(Dot(cross, cross));
        if (length <= MinRelativeArea * size * size)
        {
            // A triangle without an area has no direction. The triangles around it describe the shape
            continue;
        }
        WorldPos normal{ cross.X / length, cross.Y / length, cross.Z / length };
        double thickness = Dot(normal, corners[0] - center);
        if (thickness < 0.0)
        {
            // The winding points inward
            normal = WorldPos{ -normal.X, -normal.Y, -normal.Z };
            thickness = -thickness;
        }
        if (thickness <= MinRelativeThickness * size)
        {
            return MakeError(ErrorCode::InvalidArgument, "the convex shape is flat, or a triangle goes through its middle");
        }
        // As far as a column reaches toward the plane, seen from above
        const double planeReach = reach * (std::abs(normal.X) + std::abs(normal.Y));
        columns.Planes.push_back(ShapePlane{ normal, Dot(normal, corners[0]), planeReach });
    }
    if (columns.Planes.empty())
    {
        return MakeError(ErrorCode::InvalidArgument, "the convex shape has no triangle with an area");
    }

    for (Interval* axis : { &columns.Bounds.X, &columns.Bounds.Y })
    {
        *axis = Interval{ axis->Min - reach, axis->Max + reach };
    }
    return columns;
}

[[nodiscard]] inline Result<CapsuleColumns> MakeColumns(const CapsuleShape& shape, double reach)
{
    if (!IsInShapeRange(shape.Start) || !IsInShapeRange(shape.End))
    {
        return MakeError(ErrorCode::OutOfRange, "an end of the capsule is outside MaxShapeCoordinate");
    }
    // Written so that NaN fails too
    if (!(shape.Radius > 0.0 && shape.Radius <= MaxShapeCoordinate))
    {
        return MakeError(ErrorCode::InvalidArgument, "the radius of the capsule must be more than 0, up to MaxShapeCoordinate");
    }

    CapsuleColumns columns;
    columns.Start = shape.Start;
    columns.End = shape.End;
    const WorldPos axis = shape.End - shape.Start;
    const double length = std::sqrt(Dot(axis, axis));
    if (length > 0.0)
    {
        columns.Direction = WorldPos{ axis.X / length, axis.Y / length, axis.Z / length };
        columns.Length = length;
    }
    columns.Radius = shape.Radius;
    // The farthest a column reaches in any direction seen from above. That is too far along X and Y, which the bounds correct
    columns.GrownRadius = shape.Radius + reach * std::sqrt(2.0);

    const auto getBounds = [&shape](double start, double end, double margin) {
        return Interval{ std::min(start, end) - shape.Radius - margin, std::max(start, end) + shape.Radius + margin };
    };
    columns.Bounds = ShapeBounds{
        getBounds(shape.Start.X, shape.End.X, reach),
        getBounds(shape.Start.Y, shape.End.Y, reach),
        getBounds(shape.Start.Z, shape.End.Z, 0.0),
    };
    return columns;
}

/** The cells from firstCell to lastCell on one axis whose centers are in an interval. First is above Last if there are none. */
[[nodiscard]] inline CellRange GetCellsInInterval(const Interval& interval, int32_t firstCell, int32_t lastCell, double cellSize)
{
    CellRange range{ 0.0, -1.0 };
    // Clipped first, so a shape may reach outside the range of cell coordinates
    const Interval clipped = Intersect(interval, Interval{ (firstCell + 0.5) * cellSize, (lastCell + 0.5) * cellSize });
    if (!IsEmpty(clipped))
    {
        const bool isInRange = WorldRangeToCells(clipped.Min, clipped.Max, cellSize, range);
        FUDO_ASSERT_MSG(isInRange, "an interval clipped to cells must be in the range of cell coordinates");
    }
    return range;
}

/**
 * Calls fn(column, top) for the cells of a column at x and y that a solid from `solid.Min` up to `solid.Max` reaches into,
 * from area.Min.Z to area.Max.Z. Nothing if it reaches into none of them.
 */
template <class Fn>
void AddColumn(const GridSpace& space, const CellBox& area, int32_t x, int32_t y, const Interval& solid, Fn& fn)
{
    // Every cell that the solid reaches into, by more than the part that TouchedCells ignores
    const double reach = GetCellReach(space.CellSize, ShapeCoverage::TouchedCells);
    const CellRange zs = GetCellsInInterval(Interval{ solid.Min - reach, solid.Max + reach }, area.Min.Z, area.Max.Z, space.CellSize);
    if (zs.First > zs.Last)
    {
        return;
    }
    // A solid that goes on above the area fills its highest cell
    const double top = std::min(solid.Max, (zs.Last + 1.0) * space.CellSize);
    std::invoke(fn, CellBox{ CellCoord{ x, y, static_cast<int32_t>(zs.First) }, CellCoord{ x, y, static_cast<int32_t>(zs.Last) } }, top);
}

template <class Shape, class Fn>
[[nodiscard]] ValidationResult ForEachCellColumn(const GridSpace& space, const Shape& shape, ShapeCoverage coverage, const CellBox& area, Fn& fn)
{
    const auto columns = MakeColumns(shape, GetCellReach(space.CellSize, coverage));
    if (columns.HasError())
    {
        return Unexpected{ columns.GetError() };
    }
    if (core::IsEmpty(area))
    {
        return MakeSuccess();
    }

    const CellRange xs = GetCellsInInterval(columns->Bounds.X, area.Min.X, area.Max.X, space.CellSize);
    const CellRange ys = GetCellsInInterval(columns->Bounds.Y, area.Min.Y, area.Max.Y, space.CellSize);
    // The cells are counted in double, which is exact for them and can go one past int32_t
    for (double y = ys.First; y <= ys.Last; y += 1.0)
    {
        for (double x = xs.First; x <= xs.Last; x += 1.0)
        {
            // The shape at the center of the column, like the height of ground at its center, so a slope is not raised by the reach.
            // Only a column that the shape just reaches into from the side (e.g. under a thin wall) takes the grown shape
            const double centerX = (x + 0.5) * space.CellSize;
            const double centerY = (y + 0.5) * space.CellSize;
            Interval solid = columns->GetColumn(centerX, centerY);
            if (IsEmpty(solid))
            {
                solid = columns->GetGrownColumn(centerX, centerY);
            }
            if (!IsEmpty(solid))
            {
                AddColumn(space, area, static_cast<int32_t>(x), static_cast<int32_t>(y), solid, fn);
            }
        }
    }
    return MakeSuccess();
}
} // namespace detail

/**
 * Calls fn for every column of cells that a shape covers, with the part of the shape outside `area` left out.
 * The columns come in the order of Y, then X, and no cell is in two of them. There are none if the area is empty or the shape is outside it.
 *
 * The coverage decides the columns (seen from above). Along a column, the cells are the ones the shape reaches into at its center,
 * by more than 1/1024 of a cell: so a cell at the top or the bottom of the shape may be covered only partly.
 * A column that the shape only reaches into with TouchedCells (its center is outside the shape)
 * takes the shape grown by the coverage instead, which can be higher there (e.g. on the edge of a slope).
 *
 * Fails and does not call fn if the shape cannot be used:
 * with ErrorCode::OutOfRange if a position is beyond MaxShapeCoordinate (including NaN),
 * or ErrorCode::InvalidArgument if a triangle uses a vertex that does not exist, or the shape is flat.
 *
 * Usage:
 * @code
 * const auto fill = [&](const CellBox& column, double top) { ... };
 * if (ForEachCellColumnInShape(space, shape, ShapeCoverage::TouchedCells, area, fill).HasError()) { ... }
 * @endcode
 *
 * @param space Must have passed Validate().
 * @param area  Limits the time too, which grows with the columns of the area that are in the box around the shape.
 * @param fn    Called as fn(const CellBox& column, double top): a box that is one cell wide along X and Y,
 *              and the height of the top of the shape in its highest cell (m), from the bottom to the top of that cell.
 *              It is the top of that cell if the shape goes on above the area.
 */
template <class Fn>
    requires std::invocable<Fn&, const CellBox&, double>
[[nodiscard]] ValidationResult ForEachCellColumnInShape(
    const GridSpace& space, const ConvexShape& shape, ShapeCoverage coverage, const CellBox& area, Fn&& fn)
{
    return detail::ForEachCellColumn(space, shape, coverage, area, fn);
}

/** The same for a capsule or a sphere. Fails with ErrorCode::InvalidArgument if its radius is not more than 0 too. */
template <class Fn>
    requires std::invocable<Fn&, const CellBox&, double>
[[nodiscard]] ValidationResult ForEachCellColumnInShape(
    const GridSpace& space, const CapsuleShape& shape, ShapeCoverage coverage, const CellBox& area, Fn&& fn)
{
    return detail::ForEachCellColumn(space, shape, coverage, area, fn);
}

/**
 * Calls fn for every column of cells with ground in it, from the bottom of `area` up to the height of the ground.
 * The highest cell is the one the ground reaches into, by more than 1/1024 of a cell, so it may be covered only partly.
 * Ground above the area fills its column to the top.
 *
 * It is for ground that is only known as heights (e.g. a landscape), with nothing below it taken into account.
 * The columns come in the order of the heights.
 *
 * Fails with ErrorCode::InvalidArgument (and does not call fn) unless there is one height for each column of the area.
 *
 * @param space   Must have passed Validate().
 * @param heights The height of the ground at the center of each column (m), with X changing fastest, then Y.
 *                NoGroundHeight for a column without ground. NaN is a bug and is caught by FUDO_ASSERT.
 * @param fn      Called like the fn of ForEachCellColumnInShape, with the height of the ground as the top.
 */
template <class Fn>
    requires std::invocable<Fn&, const CellBox&, double>
[[nodiscard]] ValidationResult ForEachCellColumnInGround(const GridSpace& space, const CellBox& area, std::span<const double> heights, Fn&& fn)
{
    // The count of an empty area is 0. Otherwise it is at most 2^64, so it is compared by dividing
    const uint64_t sizeX = IsEmpty(area) ? 0 : static_cast<uint64_t>(int64_t{ area.Max.X } - area.Min.X + 1);
    const uint64_t sizeY = IsEmpty(area) ? 0 : static_cast<uint64_t>(int64_t{ area.Max.Y } - area.Min.Y + 1);
    const uint64_t heightCount = heights.size();
    const bool hasEveryHeight = sizeX == 0 ? heightCount == 0 : heightCount % sizeX == 0 && heightCount / sizeX == sizeY;
    if (!hasEveryHeight)
    {
        return MakeError(ErrorCode::InvalidArgument, "there must be one height for each column of the area");
    }

    for (std::size_t i = 0; i < heights.size(); ++i)
    {
        FUDO_ASSERT_MSG(!std::isnan(heights[i]), "a column without ground must have NoGroundHeight");
        const int32_t x = static_cast<int32_t>(area.Min.X + static_cast<int64_t>(i % sizeX));
        const int32_t y = static_cast<int32_t>(area.Min.Y + static_cast<int64_t>(i / sizeX));
        detail::AddColumn(space, area, x, y, detail::Interval{ -std::numeric_limits<double>::infinity(), heights[i] }, fn);
    }
    return MakeSuccess();
}
} // namespace fudo::core
