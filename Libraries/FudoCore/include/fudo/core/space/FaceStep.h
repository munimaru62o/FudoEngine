// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <concepts>
#include <cstdint>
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
    /** The axis to step along: AxisX, AxisY or AxisZ. */
    int32_t Axis = AxisX;

    /** +1 or -1. */
    int32_t Delta = 1;
};

/** The steps across the six faces: up and down along X, then Y, then Z. */
inline constexpr std::array<FaceStep, 6> FaceSteps{
    FaceStep{ AxisX, 1 },
    FaceStep{ AxisX, -1 },
    FaceStep{ AxisY, 1 },
    FaceStep{ AxisY, -1 },
    FaceStep{ AxisZ, 1 },
    FaceStep{ AxisZ, -1 },
};

/**
 * The cell or chunk one step away, or std::nullopt past the end of the coordinates (int32_t).
 * For coordinates of columns too, which have no AxisZ.
 */
template <class CoordType>
    requires std::same_as<typename CoordType::ValueType, int32_t>
[[nodiscard]] constexpr std::optional<CoordType> TryStep(const CoordType& coord, const FaceStep& step)
{
    // In int64_t, since a step past the end would overflow int32_t (undefined behavior)
    const int64_t next = int64_t{ coord[step.Axis] } + step.Delta;
    if (!IsInCoordRange(next))
    {
        return std::nullopt;
    }
    CoordType neighbor = coord;
    neighbor[step.Axis] = static_cast<int32_t>(next);
    return neighbor;
}
} // namespace fudo::core
