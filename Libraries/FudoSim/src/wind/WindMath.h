// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <array>

namespace fudo::sim::wind
{
// The calculations of the wind for one cell or one position.
// They only use their arguments. Wind applies them to every cell.

/**
 * Blends the values at the eight corners of a cell of a grid, by how near the position is to each.
 *
 * @param values The corners in the order (0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0), (0, 0, 1), ..., (1, 1, 1): along X first, then Y, then Z.
 * @param fractionX How far the position is from the corners at 0 toward the ones at 1 along X (0 to 1). The same for Y and Z.
 */
[[nodiscard]] inline float BlendCorners(const std::array<float, 8>& values, float fractionX, float fractionY, float fractionZ)
{
    const auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
    const float y0z0 = lerp(values[0], values[1], fractionX);
    const float y1z0 = lerp(values[2], values[3], fractionX);
    const float y0z1 = lerp(values[4], values[5], fractionX);
    const float y1z1 = lerp(values[6], values[7], fractionX);
    return lerp(lerp(y0z0, y1z0, fractionY), lerp(y0z1, y1z1, fractionY), fractionZ);
}

/**
 * How much of a face is open to the air (0 to 1): what the fuller of the two cells on its sides leaves open.
 * A face on the edge of the wind, with no cell beyond it, takes the same cell for both sides.
 *
 * @param lowerSolidShare How much of the cell on the side toward - of the face is solid (0 to 1). The same for upperSolidShare.
 */
[[nodiscard]] inline float GetOpenShare(float lowerSolidShare, float upperSolidShare)
{
    return 1.0f - std::max(lowerSolidShare, upperSolidShare);
}

/**
 * How much more air flows out of a cell than into it, per second (1/s).
 *
 * @param flowsOut The velocities on its faces toward +X, +Y and +Z (m/s), each times how open the face is (GetOpenShare).
 * @param flowsIn  The same on its faces toward -X, -Y and -Z, with the velocities positive into the cell.
 */
[[nodiscard]] inline float GetDivergence(const std::array<float, 3>& flowsOut, const std::array<float, 3>& flowsIn, float cellSize)
{
    return (flowsOut[0] - flowsIn[0] + flowsOut[1] - flowsIn[1] + flowsOut[2] - flowsIn[2]) / cellSize;
}

/**
 * One iteration of the pressure of a cell (Jacobi): the pressure that would make its divergence 0
 * if the pressures of its neighbors stayed as they are. The pressures are as in Wind (m^2/s).
 * A face that is more open lets the pressure of its neighbor count for more.
 *
 * @param openNeighborPressureSum The sum of the pressures of the neighbors across the faces that the pressure changes,
 *                                each times how open the face is (GetOpenShare).
 * @param openShareSum            The sum of how open those faces are. More than 0.
 */
[[nodiscard]] inline float RelaxPressure(float openNeighborPressureSum, float openShareSum, float divergence, float cellSize)
{
    return (openNeighborPressureSum - cellSize * cellSize * divergence) / openShareSum;
}

/**
 * Whether the ambient wind blows into the interior of the wind through a face, from a cell at the edge.
 * Such a face holds the ambient wind, so it pushes the air in, and the pressure does not change it.
 *
 * @param isLowerInterior Whether the cell on the side toward - of the face along its axis has a neighbor on every side.
 * @param isUpperInterior The same for the cell on the side toward +. False if there is no cell there.
 * @param ambientWind     The ambient wind along the axis of the face (m/s).
 */
[[nodiscard]] inline bool IsInflowFace(bool isLowerInterior, bool isUpperInterior, float ambientWind)
{
    return (!isLowerInterior && isUpperInterior && ambientWind > 0.0f) || (isLowerInterior && !isUpperInterior && ambientWind < 0.0f);
}

/**
 * Whether a face holds the ambient wind: between two cells at the edge (or at the very edge, with no cell beyond it),
 * or where the ambient wind blows into the interior (IsInflowFace).
 * The other faces are kept even by the pressure. Where the wind blows out, the edge has no pressure, so the air flows out freely.
 */
[[nodiscard]] inline bool IsAmbientFace(bool isLowerInterior, bool isUpperInterior, float ambientWind)
{
    return (!isLowerInterior && !isUpperInterior) || IsInflowFace(isLowerInterior, isUpperInterior, ambientWind);
}
} // namespace fudo::sim::wind
