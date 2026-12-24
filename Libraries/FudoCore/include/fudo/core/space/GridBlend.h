// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <cmath>
#include <cstdint>

#include "fudo/core/base/Assert.h"

namespace fudo::core
{
// Blending the values of a grid at a position between them: which cells are around it (GetAxisBlend), and how much each of them counts.

/**
 * @struct AxisBlend
 * @brief The two neighboring cells on one axis whose values are on either side of a position, and where the position is between them.
 *
 * To blend the values of a grid at a position, get one for each axis (see GetAxisBlend).
 */
struct AxisBlend
{
    /**
     * The cell whose value is at or before the position. The other cell is First + 1.
     * int64_t, since either of the two can be one outside int32_t at the ends of the range of cell coordinates.
     */
    int64_t First = 0;

    // double, although the values to blend are usually float: with a float here,
    // a step of the wind, which gets these for every face, was about 20% slower (measured with MSVC).

    /** Where the position is between the two values, from 0 (at First) to 1 (at First + 1). */
    double Fraction = 0.0;
};

/**
 * The two cells to blend for a position on one axis.
 *
 * @param offset Where in a cell its value is, from 0 (the side toward -) to 1 (the side toward +), e.g. 0.5 for a value at the center.
 * @warning A position outside the range of cell coordinates (including NaN and infinity) is a bug and is caught by FUDO_ASSERT.
 *          Check a position that may be outside with TryWorldToCell first.
 */
[[nodiscard]] inline AxisBlend GetAxisBlend(double value, double cellSize, double offset)
{
    const double position = value / cellSize - offset;
    const double first = std::floor(position);
    FUDO_ASSERT_MSG(first >= static_cast<double>(INT32_MIN) - 1.0 && first <= static_cast<double>(INT32_MAX),
        "the position is outside the range of cell coordinates");
    return AxisBlend{ static_cast<int64_t>(first), position - first };
}

/**
 * How much each of the four values around a position on a plane counts when they are blended by how near they are (bilinear).
 * The blended value is the sum of the values, each times its weight. The weights add up to 1.
 *
 * @param fractionX Where the position is between the values along X, from 0 (at the first) to 1 (at the next). See AxisBlend::Fraction.
 * @param fractionY The same along Y.
 * @return The weights of the values at (0, 0), (1, 0), (0, 1) and (1, 1): along X first, then Y.
 */
[[nodiscard]] inline std::array<float, 4> GetCornerWeights(float fractionX, float fractionY)
{
    return {
        (1.0f - fractionX) * (1.0f - fractionY),
        fractionX * (1.0f - fractionY),
        (1.0f - fractionX) * fractionY,
        fractionX * fractionY,
    };
}

/**
 * Blends the eight values around a position in space, by how near the position is to each (trilinear).
 *
 * @param values The values in the order (0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0), (0, 0, 1), ..., (1, 1, 1): along X first, then Y, then Z.
 * @param fractionX Where the position is between the values along X, from 0 (at the first) to 1 (at the next). See AxisBlend::Fraction.
 * @param fractionY The same along Y.
 * @param fractionZ The same along Z.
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
} // namespace fudo::core
