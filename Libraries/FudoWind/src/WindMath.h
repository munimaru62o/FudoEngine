// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <cmath>

#include "fudo/wind/WindVelocity.h"

namespace fudo::wind
{
/** Whether every component of a wind is within MaxWindSpeed. False for NaN. */
[[nodiscard]] inline bool IsWithinMaxSpeed(const WindVelocity& wind)
{
    const auto isInRange = [](float speed) { return std::abs(speed) <= MaxWindSpeed; };
    return isInRange(wind.X) && isInRange(wind.Y) && isInRange(wind.Z);
}

// The calculations of the wind for one cell or one face.
// They only use their arguments. Wind applies them to every cell.

/**
 * How open the face of a cell toward - along an axis is, at the edge of the wind where no cell before it holds the face:
 * as open as the cell leaves it.
 */
[[nodiscard]] inline float GetEdgeFaceOpenShare(float solidShare)
{
    return 1.0f - solidShare;
}

/**
 * How much more air flows out of a cell than into it, per second (1/s).
 *
 * @param flowsOut The velocities on its faces toward +X, +Y and +Z (m/s), each times how open the face is (see Wind::SetObstacles).
 * @param flowsIn  The same on its faces toward -X, -Y and -Z, with the velocities positive into the cell.
 */
[[nodiscard]] inline float GetDivergence(const std::array<float, 3>& flowsOut, const std::array<float, 3>& flowsIn, float cellSize)
{
    return (flowsOut[0] - flowsIn[0] + flowsOut[1] - flowsIn[1] + flowsOut[2] - flowsIn[2]) / cellSize;
}

/**
 * One refinement of the pressure of a cell: the pressure that would make its divergence 0
 * if the pressures of its neighbors stayed as they are. The pressures are as in Wind (m^2/s).
 * A face that is more open lets the pressure of its neighbor count for more.
 *
 * @param openNeighborPressureSum The sum of the pressures of the neighbors across the faces that the pressure changes,
 *                                each times how open the face is (see Wind::SetObstacles).
 * @param openShareSum            The sum of how open those faces are. At least MinWindOpenShare, so the pressure does not overflow.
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
} // namespace fudo::wind
