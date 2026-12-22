// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <optional>

#include "fudo/core/space/Coord.h"

namespace fudo::core
{
/**
 * @struct FaceStep
 * @brief A step from a cell or a chunk to the neighbor that shares one of its faces.
 *
 * Usage:
 * @code
 * for (const FaceStep& step : FaceSteps)
 * {
 *     if (const std::optional<CellCoord> neighbor = TryStep(cell, step); neighbor.has_value()) { ... }
 * }
 * @endcode
 */
struct FaceStep
{
    /** The axis to step along: 0 for X, 1 for Y and 2 for Z. */
    int32_t Axis = 0;

    /** +1 or -1. */
    int32_t Delta = 1;
};

/** The steps across the six faces: up and down along X, then Y, then Z. */
inline constexpr std::array<FaceStep, 6> FaceSteps{
    FaceStep{ 0, 1 },
    FaceStep{ 0, -1 },
    FaceStep{ 1, 1 },
    FaceStep{ 1, -1 },
    FaceStep{ 2, 1 },
    FaceStep{ 2, -1 },
};

/** The cell or chunk one step away, or std::nullopt past the end of the coordinates (int32_t). */
template <class Tag>
[[nodiscard]] constexpr std::optional<Vec3<Tag, int32_t>> TryStep(const Vec3<Tag, int32_t>& coord, const FaceStep& step)
{
    // In int64_t, since a step past the end would overflow int32_t (undefined behavior)
    const int64_t next = int64_t{ coord[step.Axis] } + step.Delta;
    if (next < std::numeric_limits<int32_t>::min() || next > std::numeric_limits<int32_t>::max())
    {
        return std::nullopt;
    }
    Vec3<Tag, int32_t> neighbor = coord;
    neighbor[step.Axis] = static_cast<int32_t>(next);
    return neighbor;
}
} // namespace fudo::core
