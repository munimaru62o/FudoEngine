// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>

#include "fudo/core/grid/CellBoxLayout.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridBlend.h"

namespace fudo::wind
{
/**
 * The velocity along an axis at a position, blended from the 8 faces of that axis around it.
 *
 * @param pos         Must be in a cell of the layout. Some of the faces around it can still belong to cells outside the layout.
 * @param axis        The faces are on the side toward + of their cells along it.
 * @param readFace    Called as readFace(std::size_t index): the velocity of the face of a cell of the layout, by the index of the cell.
 * @param readOutside Called as readOutside(const CellCoord& local): the same for a cell outside the layout, counted from its first cell.
 */
template <class ReadFace, class ReadOutside>
    requires(std::invocable<ReadFace&, std::size_t> && std::invocable<ReadOutside&, const core::CellCoord&>)
[[nodiscard]] float BlendFacesAround(
    const core::CellBoxLayout& layout, double cellSize, const core::WorldPos& pos, int32_t axis, ReadFace&& readFace, ReadOutside&& readOutside)
{
    core::CellCoord first;
    std::array<float, core::CellCoord::AxisCount> fractions{};
    for (int32_t posAxis = 0; posAxis < core::CellCoord::AxisCount; ++posAxis)
    {
        // At the centers of the cells along the other axes
        const double faceOffset = posAxis == axis ? 1.0 : 0.5;
        const core::AxisBlend blend = core::GetAxisBlend(pos[posAxis], cellSize, faceOffset);
        // From -1 to the size - 1, since pos is in the layout. First itself can be one past int32_t
        first[posAxis] = static_cast<int32_t>(blend.First - layout.GetCells().Min[posAxis]);
        fractions[posAxis] = static_cast<float>(blend.Fraction);
    }
    const core::CellCoord last = first + core::CellCoord{ 1, 1, 1 };

    // In the order of BlendCorners: along X first, then Y, then Z.
    // So each bit of the number of a corner (0 to 7) tells its side along one axis, 0 for first and 1 for last:
    // the lowest bit for X, the next for Y, the highest for Z (e.g. 5 = 0b101 is last along X and Z, and first along Y)
    std::array<float, 8> corners{};
    if (layout.ContainsLocal(first) && layout.ContainsLocal(last))
    {
        // Most positions are here, and working out the index of each corner again costs more than the blend
        const std::size_t base = layout.ToIndex(first);
        const std::size_t nextY = layout.GetStride(core::AxisY);
        const std::size_t nextZ = layout.GetStride(core::AxisZ);
        for (std::size_t i = 0; i < corners.size(); ++i)
        {
            // From the index of first, one step along each axis whose bit is 1 (a step along X is 1)
            corners[i] = std::invoke(readFace, base + (i & 1) + ((i >> 1) & 1) * nextY + ((i >> 2) & 1) * nextZ);
        }
    }
    else
    {
        for (std::size_t i = 0; i < corners.size(); ++i)
        {
            const core::CellCoord corner{
                (i & 1) != 0 ? last.X : first.X,
                (i & 2) != 0 ? last.Y : first.Y,
                (i & 4) != 0 ? last.Z : first.Z,
            };
            corners[i] = layout.ContainsLocal(corner) ? std::invoke(readFace, layout.ToIndex(corner)) : std::invoke(readOutside, corner);
        }
    }
    return core::BlendCorners(corners, fractions[0], fractions[1], fractions[2]);
}
} // namespace fudo::wind
