// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <limits>
#include <span>

#include "fudo/core/Api.h"
#include "fudo/core/base/FunctionRef.h"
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
     * @note A thin wall that leans can still have openings, since a column whose center is in it only gets the part at its center.
     */
    TouchedCells,

    /**
     * Like CellCenters for a shape at least one cell thick, and like TouchedCells for a thinner one.
     * So a thick shape keeps its size, and a wall still has no way through from one cell to the next across a face
     * (except a thin one that leans, see TouchedCells).
     *
     * The thickness is measured horizontally, not seen from above: a thin wall that leans is thin, and a thin floor is not.
     * A shape is thick if a horizontal disc as wide as a cell fits into it, with its center at the middle of the shape
     * (the average of the vertices of a ConvexShape). An uneven shape can count as thin even if the disc fits in elsewhere.
     *
     * @note A thick shape can still have holes where it gets thinner than a cell, e.g. at the tip of a wedge.
     */
    ByThickness,
};

/** The largest absolute value of a coordinate or radius of a shape (m), so nothing overflows in the calculation. */
inline constexpr double MaxShapeCoordinate = 1.0e12;

/** The height of the ground for a column without any (e.g. a hole in a landscape): below every cell, so no cell is filled. */
inline constexpr double NoGroundHeight = std::numeric_limits<double>::lowest();

/**
 * Calls fn for every column of cells that a shape covers, with the part of the shape outside `area` left out.
 * The columns come in the order of Y, then X, and no cell is in two of them. There are none if the area is empty or the shape is outside it.
 *
 * The coverage decides the columns (seen from above). Along a column, the cells are the ones the shape reaches into at its center,
 * by more than 1/1024 of a cell: so a cell at the top or the bottom of the shape may be covered only partly.
 * A column that the shape only reaches into from the side (its center is outside the shape, e.g. with TouchedCells)
 * takes the shape grown by the coverage instead, which can be higher there (e.g. on the edge of a slope).
 *
 * Fails and does not call fn if the shape cannot be used:
 * with ErrorCode::OutOfRange if a position is beyond MaxShapeCoordinate (including NaN),
 * or ErrorCode::InvalidArgument if a triangle uses a vertex that does not exist, or the shape is flat.
 *
 * Usage:
 * @code
 * const auto fill = [&](const CellBox& column, double top) { ... };
 * if (ForEachCellColumnInShape(space, shape, ShapeCoverage::ByThickness, area, fill).HasError()) { ... }
 * @endcode
 *
 * @param space Must have passed Validate().
 * @param area  Limits the time too, which grows with the columns of the area that are in the box around the shape.
 * @param fn    Called as fn(const CellBox& column, double top): a box that is one cell wide along X and Y,
 *              and the height of the top of the shape in its highest cell (m), from the bottom to the top of that cell.
 *              It is the top of that cell if the shape goes on above the area.
 */
[[nodiscard]] FUDO_CORE_API ValidationResult ForEachCellColumnInShape(
    const GridSpace& space, const ConvexShape& shape, ShapeCoverage coverage, const CellBox& area, FunctionRef<void(const CellBox&, double)> fn);

/** The same for a capsule or a sphere. Fails with ErrorCode::InvalidArgument if its radius is not more than 0 too. */
[[nodiscard]] FUDO_CORE_API ValidationResult ForEachCellColumnInShape(
    const GridSpace& space, const CapsuleShape& shape, ShapeCoverage coverage, const CellBox& area, FunctionRef<void(const CellBox&, double)> fn);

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
[[nodiscard]] FUDO_CORE_API ValidationResult ForEachCellColumnInGround(
    const GridSpace& space, const CellBox& area, std::span<const double> heights, FunctionRef<void(const CellBox&, double)> fn);
} // namespace fudo::core
