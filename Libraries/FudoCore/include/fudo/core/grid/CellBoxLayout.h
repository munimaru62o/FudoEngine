// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

#include "fudo/core/base/Assert.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"

namespace fudo::core
{
/**
 * @class CellBoxLayout
 * @brief Where the cells of a box are in an array with one value per cell: along X first, then Y, then Z, as ForEachCellInBox visits them.
 *
 * For a field whose cells are all calculated, over a box of a fixed size (e.g. the air of the wind).
 * The neighbors of a cell are always at the same distances in the array (see GetStride), with no chunks to look up,
 * so such a field is calculated several times faster than in a DenseChunkedGrid.
 * A field that only has values in some places, or that can rest in some of them (e.g. the terrain and the water), belongs in a DenseChunkedGrid.
 *
 * The layout keeps no values. A field usually has several arrays, which share one layout.
 *
 * A position in the box ("local") is a cell counted from the first cell of the box, so it goes from (0, 0, 0) to the size - 1.
 *
 * Usage:
 * @code
 * const CellBoxLayout layout(cells);
 * std::vector<float> heats(static_cast<std::size_t>(layout.GetCellCount()));
 *
 * if (layout.Contains(cell))
 * {
 *     const std::size_t index = layout.ToIndex(layout.ToLocal(cell));
 *     const float heat = heats[index];
 *     const float next = heats[index + layout.GetStride(AxisX)];   // The cell toward +X, if it is in the box too
 * }
 * @endcode
 */
class CellBoxLayout
{
  public:
    /** The most cells a layout can have. */
    static constexpr int32_t MaxCellCount = std::numeric_limits<int32_t>::max();

  public:
    /** @param cells Must not be empty or have more than MaxCellCount cells (asserts, and the behavior is undefined then). */
    explicit CellBoxLayout(const CellBox& cells)
        : Cells(cells)
    {
        FUDO_ASSERT_MSG(!IsEmpty(cells) && !HasMoreCellsThan(cells, MaxCellCount), "the box must have from 1 to MaxCellCount cells");
        // With at most MaxCellCount cells, each size fits in int32_t too
        for (int32_t axis = 0; axis < CellCoord::AxisCount; ++axis)
        {
            Sizes[axis] = static_cast<int32_t>(int64_t{ cells.Max[axis] } - cells.Min[axis] + 1);
        }
    }

  public:
    [[nodiscard]] const CellBox& GetCells() const { return Cells; }

    /** The number of cells along X, Y and Z. */
    [[nodiscard]] const CellCoord& GetSizes() const { return Sizes; }

    /** The box as positions counted from its first cell: from (0, 0, 0) to the sizes - 1. */
    [[nodiscard]] CellBox GetLocalCells() const { return CellBox{ CellCoord{ 0, 0, 0 }, Sizes - CellCoord{ 1, 1, 1 } }; }

    [[nodiscard]] int32_t GetCellCount() const { return Sizes.X * Sizes.Y * Sizes.Z; }

    [[nodiscard]] bool Contains(const CellCoord& cell) const { return IsInBox(Cells, cell); }

    /** Whether a position counted from the first cell is in the box, e.g. one step from another position. */
    [[nodiscard]] bool ContainsLocal(const CellCoord& local) const { return IsInBox(GetLocalCells(), local); }

    /** The position in the box of a cell that is in it. */
    [[nodiscard]] CellCoord ToLocal(const CellCoord& cell) const
    {
        FUDO_ASSERT_MSG(Contains(cell), "the cell is outside the box");
        return cell - Cells.Min;
    }

    /** The index in the arrays of a position in the box. */
    [[nodiscard]] std::size_t ToIndex(const CellCoord& local) const
    {
        FUDO_ASSERT_MSG(ContainsLocal(local), "the position is outside the box");
        return static_cast<std::size_t>(local.X + (local.Y + local.Z * Sizes.Y) * Sizes.X);
    }

    /** How much the index grows with one step along an axis (AxisX, AxisY or AxisZ). */
    [[nodiscard]] std::size_t GetStride(int32_t axis) const
    {
        FUDO_ASSERT_MSG(axis >= 0 && axis < CellCoord::AxisCount, "the axis must be 0, 1 or 2");
        if (axis == AxisX)
        {
            return 1;
        }
        if (axis == AxisY)
        {
            return static_cast<std::size_t>(Sizes.X);
        }
        return static_cast<std::size_t>(Sizes.X * Sizes.Y);
    }

  private:
    CellBox Cells;
    CellCoord Sizes;
};
} // namespace fudo::core
