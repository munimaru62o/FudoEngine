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
// The cells are given as boxes, so they can be used as they are to fill a grid.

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
 * @brief Which cells count as covered by a shape.
 */
enum class ShapeCoverage : uint8_t
{
    /**
     * The cells whose centers are in the shape.
     * The closest to the real size, but a shape thinner than a cell can have holes or no cells at all.
     */
    CellCenters,

    /**
     * Every cell that the shape reaches into, so even a thin wall has no holes.
     * The shape becomes up to one cell larger on each side.
     *
     * Reaching in by less than 1/1024 of a cell does not count,
     * so a shape that ends at a cell boundary does not cover the cells behind it because of rounding errors.
     *
     * @note Near slanted edges and round parts, it can include cells that the shape only comes close to.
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
};

/**
 * @struct ConvexRows
 * @brief A ConvexShape grown by the reach of the cells, to cut with rows of cells.
 */
struct ConvexRows
{
    ShapeBounds Bounds;
    std::vector<ShapePlane> Planes;

    /** The part of the row along X at y and z that is in the shape. */
    [[nodiscard]] Interval GetRow(double y, double z) const
    {
        Interval row = Bounds.X;
        for (const ShapePlane& plane : Planes)
        {
            row = Intersect(row, SolveAtMost(plane.Normal.X, plane.Distance - plane.Normal.Y * y - plane.Normal.Z * z));
        }
        return row;
    }
};

/**
 * @struct CapsuleRows
 * @brief A CapsuleShape grown by the reach of the cells, to cut with rows of cells.
 */
struct CapsuleRows
{
    ShapeBounds Bounds;
    WorldPos Start;
    WorldPos End;

    /** From Start to End, with the length 1. Zero for a sphere. */
    WorldPos Direction;
    double Length = 0.0;
    double Radius = 0.0;

    /** The part of the row along X at y and z that is in the shape. */
    [[nodiscard]] Interval GetRow(double y, double z) const
    {
        if (Length <= 0.0)
        {
            // A sphere: both ends are the same
            return Intersect(Bounds.X, GetSphereRow(Start, y, z));
        }
        // The row can leave through the round ends or the side between them.
        // A capsule is convex, so the interval around the parts in each is exactly the part in the capsule
        const Interval ends = Enclose(GetSphereRow(Start, y, z), GetSphereRow(End, y, z));
        return Intersect(Bounds.X, Enclose(ends, GetSideRow(y, z)));
    }

  private:
    [[nodiscard]] Interval GetSphereRow(const WorldPos& center, double y, double z) const
    {
        const double dy = y - center.Y;
        const double dz = z - center.Z;
        const double squaredHalfRow = Radius * Radius - dy * dy - dz * dz;
        if (squaredHalfRow < 0.0)
        {
            return EmptyInterval;
        }
        const double halfRow = std::sqrt(squaredHalfRow);
        return Interval{ center.X - halfRow, center.X + halfRow };
    }

    /** The part in the cylinder between the planes through Start and End, which must not be the same. */
    [[nodiscard]] Interval GetSideRow(double y, double z) const
    {
        // Positions on the row are counted from Start, so a row position x is `along + Direction.X * x` along the axis
        const double dy = y - Start.Y;
        const double dz = z - Start.Z;
        const double along = Direction.Y * dy + Direction.Z * dz;

        // How fast a point that moves along the row gets away from the axis. 0 if they are parallel
        const double slope = std::sqrt(Direction.Y * Direction.Y + Direction.Z * Direction.Z);
        Interval cylinder;
        if (slope == 0.0)
        {
            cylinder = dy * dy + dz * dz <= Radius * Radius ? Interval{} : EmptyInterval;
        }
        else
        {
            // The row is in the cylinder for the same length on both sides of the point where it is closest to the axis.
            // Solving a quadratic equation for the ends would be shorter,
            // but its large squares cancel out in a long capsule, and the radius gets lost in their rounding errors
            const double closestDistance = (dz * Direction.Y - dy * Direction.Z) / slope;
            const double squaredHalfChord = Radius * Radius - closestDistance * closestDistance;
            if (squaredHalfChord < 0.0)
            {
                return EmptyInterval;
            }
            const double closest = Direction.X * along / (slope * slope);
            const double halfRow = std::sqrt(squaredHalfChord) / slope;
            cylinder = Interval{ closest - halfRow, closest + halfRow };
        }
        const Interval betweenEnds = Intersect(SolveAtMost(-Direction.X, along), SolveAtMost(Direction.X, Length - along));
        const Interval side = Intersect(cylinder, betweenEnds);
        return IsEmpty(side) ? EmptyInterval : Interval{ Start.X + side.Min, Start.X + side.Max };
    }
};

[[nodiscard]] inline Result<ConvexRows> MakeRows(const ConvexShape& shape, double reach)
{
    if (shape.Vertices.empty() || shape.Triangles.size() % 3 != 0)
    {
        return MakeError(ErrorCode::InvalidArgument, "the convex shape needs vertices, and three indices for each triangle");
    }

    ConvexRows rows;
    rows.Bounds = ShapeBounds{ EmptyInterval, EmptyInterval, EmptyInterval };
    WorldPos center;
    for (const WorldPos& vertex : shape.Vertices)
    {
        if (!IsInShapeRange(vertex))
        {
            return MakeError(ErrorCode::OutOfRange, "a vertex of the convex shape is outside MaxShapeCoordinate");
        }
        rows.Bounds.X = Enclose(rows.Bounds.X, Interval{ vertex.X, vertex.X });
        rows.Bounds.Y = Enclose(rows.Bounds.Y, Interval{ vertex.Y, vertex.Y });
        rows.Bounds.Z = Enclose(rows.Bounds.Z, Interval{ vertex.Z, vertex.Z });
        center = center + vertex;
    }
    const double vertexCount = static_cast<double>(shape.Vertices.size());
    center = WorldPos{ center.X / vertexCount, center.Y / vertexCount, center.Z / vertexCount };

    const double size =
        std::max({ rows.Bounds.X.Max - rows.Bounds.X.Min, rows.Bounds.Y.Max - rows.Bounds.Y.Min, rows.Bounds.Z.Max - rows.Bounds.Z.Min });
    // Relative to the size of the shape. Anything smaller cannot be told from a rounding error
    constexpr double MinRelativeArea = 1.0e-12;
    constexpr double MinRelativeThickness = 1.0e-9;

    rows.Planes.reserve(shape.Triangles.size() / 3);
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
        // Moved outward by as far as a cell reaches toward the plane
        const double cellReach = reach * (std::abs(normal.X) + std::abs(normal.Y) + std::abs(normal.Z));
        rows.Planes.push_back(ShapePlane{ normal, Dot(normal, corners[0]) + cellReach });
    }
    if (rows.Planes.empty())
    {
        return MakeError(ErrorCode::InvalidArgument, "the convex shape has no triangle with an area");
    }

    for (Interval* axis : { &rows.Bounds.X, &rows.Bounds.Y, &rows.Bounds.Z })
    {
        *axis = Interval{ axis->Min - reach, axis->Max + reach };
    }
    return rows;
}

[[nodiscard]] inline Result<CapsuleRows> MakeRows(const CapsuleShape& shape, double reach)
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

    CapsuleRows rows;
    rows.Start = shape.Start;
    rows.End = shape.End;
    const WorldPos axis = shape.End - shape.Start;
    const double length = std::sqrt(Dot(axis, axis));
    if (length > 0.0)
    {
        rows.Direction = WorldPos{ axis.X / length, axis.Y / length, axis.Z / length };
        rows.Length = length;
    }
    // Grown by the distance to a corner of the cell, the farthest it reaches in any direction.
    // That is too far along the axes, which the bounds correct
    rows.Radius = shape.Radius + reach * std::sqrt(3.0);

    const double margin = shape.Radius + reach;
    const auto getBounds = [margin](double start, double end) { return Interval{ std::min(start, end) - margin, std::max(start, end) + margin }; };
    rows.Bounds = ShapeBounds{
        getBounds(shape.Start.X, shape.End.X),
        getBounds(shape.Start.Y, shape.End.Y),
        getBounds(shape.Start.Z, shape.End.Z),
    };
    return rows;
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

template <class Shape, class Fn>
[[nodiscard]] ValidationResult ForEachCellRow(const GridSpace& space, const Shape& shape, ShapeCoverage coverage, const CellBox& area, Fn& fn)
{
    const auto rows = MakeRows(shape, GetCellReach(space.CellSize, coverage));
    if (rows.HasError())
    {
        return Unexpected{ rows.GetError() };
    }
    if (core::IsEmpty(area))
    {
        return MakeSuccess();
    }

    const CellRange ys = GetCellsInInterval(rows->Bounds.Y, area.Min.Y, area.Max.Y, space.CellSize);
    const CellRange zs = GetCellsInInterval(rows->Bounds.Z, area.Min.Z, area.Max.Z, space.CellSize);
    // The cells are counted in double, which is exact for them and can go one past int32_t
    for (double z = zs.First; z <= zs.Last; z += 1.0)
    {
        for (double y = ys.First; y <= ys.Last; y += 1.0)
        {
            const Interval row = rows->GetRow((y + 0.5) * space.CellSize, (z + 0.5) * space.CellSize);
            const CellRange xs = GetCellsInInterval(row, area.Min.X, area.Max.X, space.CellSize);
            if (xs.First <= xs.Last)
            {
                const CellBox cells{
                    CellCoord{ static_cast<int32_t>(xs.First), static_cast<int32_t>(y), static_cast<int32_t>(z) },
                    CellCoord{ static_cast<int32_t>(xs.Last), static_cast<int32_t>(y), static_cast<int32_t>(z) },
                };
                std::invoke(fn, cells);
            }
        }
    }
    return MakeSuccess();
}
} // namespace detail

/**
 * Calls fn for every row of cells along X that a shape covers, with the part of the shape outside `area` left out.
 * The rows come in the order of Z, then Y, and no cell is in two of them. There are none if the area is empty or the shape is outside it.
 *
 * Fails and does not call fn if the shape cannot be used:
 * with ErrorCode::OutOfRange if a position is beyond MaxShapeCoordinate (including NaN),
 * or ErrorCode::InvalidArgument if a triangle uses a vertex that does not exist, or the shape is flat.
 *
 * Usage:
 * @code
 * std::vector<CellBox> rows;
 * const auto addRow = [&rows](const CellBox& row) { rows.push_back(row); };
 * if (ForEachCellRowInShape(space, shape, ShapeCoverage::TouchedCells, area, addRow).HasError()) { ... }
 * @endcode
 *
 * @param space Must have passed Validate().
 * @param area  Limits the time too, which grows with the cells of the area that are in the box around the shape.
 * @param fn    Called as fn(const CellBox&), with a box that is one cell high along Y and Z.
 */
template <class Fn>
    requires std::invocable<Fn&, const CellBox&>
[[nodiscard]] ValidationResult ForEachCellRowInShape(
    const GridSpace& space, const ConvexShape& shape, ShapeCoverage coverage, const CellBox& area, Fn&& fn)
{
    return detail::ForEachCellRow(space, shape, coverage, area, fn);
}

/** The same for a capsule or a sphere. Fails with ErrorCode::InvalidArgument if its radius is not more than 0 too. */
template <class Fn>
    requires std::invocable<Fn&, const CellBox&>
[[nodiscard]] ValidationResult ForEachCellRowInShape(
    const GridSpace& space, const CapsuleShape& shape, ShapeCoverage coverage, const CellBox& area, Fn&& fn)
{
    return detail::ForEachCellRow(space, shape, coverage, area, fn);
}

/**
 * Calls fn for every column of cells with ground in it, from the bottom of `area` up to the height of the ground.
 * The highest cell is the last one whose center is not above the ground. Ground above the area fills its column to the top.
 *
 * It is for ground that is only known as heights (e.g. a landscape), with nothing below it taken into account.
 * The columns come in the order of the heights.
 *
 * Fails with ErrorCode::InvalidArgument (and does not call fn) unless there is one height for each column of the area.
 *
 * @param space   Must have passed Validate().
 * @param heights The height of the ground at the center of each column (m), with X changing fastest, then Y.
 *                NoGroundHeight for a column without ground. NaN is a bug and is caught by FUDO_ASSERT.
 * @param fn      Called as fn(const CellBox&), with a box that is one cell wide along X and Y.
 */
template <class Fn>
    requires std::invocable<Fn&, const CellBox&>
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
        const detail::Interval ground{ -std::numeric_limits<double>::infinity(), heights[i] };
        const detail::CellRange zs = detail::GetCellsInInterval(ground, area.Min.Z, area.Max.Z, space.CellSize);
        if (zs.First > zs.Last)
        {
            continue;
        }
        const int32_t x = static_cast<int32_t>(area.Min.X + static_cast<int64_t>(i % sizeX));
        const int32_t y = static_cast<int32_t>(area.Min.Y + static_cast<int64_t>(i / sizeX));
        std::invoke(fn, CellBox{ CellCoord{ x, y, static_cast<int32_t>(zs.First) }, CellCoord{ x, y, static_cast<int32_t>(zs.Last) } });
    }
    return MakeSuccess();
}
} // namespace fudo::core
