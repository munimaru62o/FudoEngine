// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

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
 * How much more air flows out of a cell than into it, per second (1/s).
 *
 * @param velocitiesOut The velocities on its faces toward +X, +Y and +Z (m/s).
 * @param velocitiesIn  The velocities on its faces toward -X, -Y and -Z (m/s), positive into the cell.
 */
[[nodiscard]] inline float GetDivergence(const std::array<float, 3>& velocitiesOut, const std::array<float, 3>& velocitiesIn, float cellSize)
{
    return (velocitiesOut[0] - velocitiesIn[0] + velocitiesOut[1] - velocitiesIn[1] + velocitiesOut[2] - velocitiesIn[2]) / cellSize;
}

/**
 * One iteration of the pressure of a cell (Jacobi): the pressure that would make its divergence 0
 * if the pressures of its neighbors stayed as they are. The pressures are as in Wind (m^2/s).
 *
 * @param neighborPressureSum The sum of the pressures of the neighbors across the faces that the pressure changes.
 * @param neighborCount       How many those neighbors are (1 to 6). The other faces hold their velocity.
 */
[[nodiscard]] inline float RelaxPressure(float neighborPressureSum, int neighborCount, float divergence, float cellSize)
{
    return (neighborPressureSum - cellSize * cellSize * divergence) / static_cast<float>(neighborCount);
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
