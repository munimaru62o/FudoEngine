// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <limits>

namespace fudo::water
{
/**
 * @struct HeightRange
 * @brief A range of heights in a column (m), e.g. where a layer is open, or where a surface draws the water.
 *
 * Without any values, it has no heights: Floor is above Ceiling.
 */
struct HeightRange
{
    float Floor = std::numeric_limits<float>::infinity();

    /** Infinity if it is open to the sky. */
    float Ceiling = -std::numeric_limits<float>::infinity();
};
} // namespace fudo::water
