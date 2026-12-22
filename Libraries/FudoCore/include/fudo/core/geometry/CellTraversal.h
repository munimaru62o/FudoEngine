// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <concepts>
#include <cstdint>
#include <functional>
#include <limits>

#include "fudo/core/base/Result.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"

namespace fudo::core
{
namespace detail
{
/**
 * @struct SegmentAxis
 * @brief How a segment crosses the cells along one axis, for ForEachCellOnSegment.
 *
 * Positions on the segment are given by a parameter t, 0 at its start and 1 at its end.
 */
struct SegmentAxis
{
    /** +1 or -1 toward the end's cell, or 0 if the segment stays in one cell along this axis. */
    int32_t Step = 0;

    /** The cells still to step along this axis before the end's cell. */
    int64_t Remaining = 0;

    /** The start of the segment along this axis (m). */
    double From = 0.0;

    /** The end minus the start of the segment along this axis (m). Not 0 if Step is not 0. */
    double Length = 0.0;

    /** The t of the next cell boundary along this axis. */
    double NextT = std::numeric_limits<double>::infinity();
};

/**
 * Where on the segment it leaves `cell` along the axis, as t (0 at the start of the segment, 1 at its end):
 * at the max corner of the cell when going up, its min corner when going down.
 * A start exactly on the min corner going down leaves at t = 0, so the first step comes right away.
 */
[[nodiscard]] inline double GetExitT(const SegmentAxis& axis, int32_t cell, double cellSize)
{
    // Computed from the cell each time, instead of adding the t between two boundaries to the last one.
    // Adding would gather rounding errors step by step,
    // so two boundaries that the segment crosses at the same point could get different t values
    const double boundary = (static_cast<double>(cell) + (axis.Step > 0 ? 1.0 : 0.0)) * cellSize;
    return (boundary - axis.From) / axis.Length;
}

/** The crossing along one axis of a segment from `from` (in firstCell) to `to` (in lastCell). */
[[nodiscard]] inline SegmentAxis MakeSegmentAxis(double from, double to, int32_t firstCell, int32_t lastCell, double cellSize)
{
    SegmentAxis axis;
    if (firstCell == lastCell)
    {
        return axis;
    }
    axis.Step = lastCell > firstCell ? 1 : -1;
    // In int64_t, since the cells can be up to 2^32 apart
    axis.Remaining = axis.Step > 0 ? int64_t{ lastCell } - firstCell : int64_t{ firstCell } - lastCell;

    // The ends are in different cells along this axis, so the length is not 0
    axis.From = from;
    axis.Length = to - from;
    axis.NextT = GetExitT(axis, firstCell, cellSize);
    return axis;
}
} // namespace detail

/**
 * Gives fn every cell that a line segment from `from` to `to` (world positions, m) passes through,
 * in order from the cell of `from`, until fn returns false or the cell of `to` has been given.
 *
 * Each cell shares a face with the one before it,
 * so the cell before a given cell is the neighbor across the face the segment entered through
 * (e.g. the empty cell in front of a hit, to place something on the hit surface).
 * Where the segment passes exactly through an edge or a corner of cells,
 * one of the cells beside it is given too, to keep the cells face to face.
 * Which one is decided by the rounded t values of the boundaries, usually the one along X, then Y, then Z,
 * but that order is not guaranteed. The same input always gives the same cells.
 *
 * It knows only the grid's geometry, not what the cells hold.
 * What counts as a hit, and what to do with it, is up to the caller.
 *
 * Fails with ErrorCode::OutOfRange, without calling fn, if an end is outside the range of cell coordinates
 * (including NaN and infinity), in every build, so it can take positions from outside the program (e.g. Blueprint input).
 *
 * Usage:
 * @code
 * std::optional<CellCoord> hit;
 * const ValidationResult result = ForEachCellOnSegment(space, from, to, [&](const CellCoord& cell) {
 *     if (terrain.GetMaterial(cell) != EmptyMaterialId)
 *     {
 *         hit = cell;
 *         return false;   // Stop at the first filled cell
 *     }
 *     return true;
 * });
 * @endcode
 *
 * @param fn Called as fn(const CellCoord&), returning true to go on to the next cell or false to stop.
 * @note The number of cells grows with the length of the segment in cells,
 *       so a caller limits the length (e.g. with a trace distance).
 */
template <class Fn>
    requires std::predicate<Fn&, const CellCoord&>
[[nodiscard]] ValidationResult ForEachCellOnSegment(const GridSpace& space, const WorldPos& from, const WorldPos& to, Fn&& fn)
{
    const Result<CellCoord> firstCell = TryWorldToCell(space, from);
    const Result<CellCoord> lastCell = TryWorldToCell(space, to);
    if (firstCell.HasError() || lastCell.HasError())
    {
        return MakeError(ErrorCode::OutOfRange, "the segment is outside the range of cell coordinates");
    }

    detail::SegmentAxis axes[] = {
        detail::MakeSegmentAxis(from.X, to.X, firstCell->X, lastCell->X, space.CellSize),
        detail::MakeSegmentAxis(from.Y, to.Y, firstCell->Y, lastCell->Y, space.CellSize),
        detail::MakeSegmentAxis(from.Z, to.Z, firstCell->Z, lastCell->Z, space.CellSize),
    };
    CellCoord cell = *firstCell;
    while (true)
    {
        // Through a const reference, so fn cannot move the traversal
        const CellCoord& current = cell;
        if (!std::invoke(fn, current))
        {
            break;
        }

        // Step along the axis whose next boundary comes first, among the axes that still have cells to step.
        // The steps are counted instead of comparing positions,
        // so the traversal ends exactly at the cell of `to` even if the t values are rounded
        int32_t nextAxis = -1;
        for (int32_t i = 0; i < CellCoord::AxisCount; ++i)
        {
            if (axes[i].Remaining > 0 && (nextAxis < 0 || axes[i].NextT < axes[nextAxis].NextT))
            {
                nextAxis = i;
            }
        }
        if (nextAxis < 0)
        {
            break; // The cell of `to` has been given
        }
        cell[nextAxis] += axes[nextAxis].Step;
        axes[nextAxis].NextT = detail::GetExitT(axes[nextAxis], cell[nextAxis], space.CellSize);
        --axes[nextAxis].Remaining;
    }
    return MakeSuccess();
}
} // namespace fudo::core
