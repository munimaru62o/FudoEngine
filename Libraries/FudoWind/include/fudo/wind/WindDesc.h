// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>

#include "fudo/core/base/Result.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/wind/Api.h"
#include "fudo/wind/WindVelocity.h"

namespace fudo::wind
{
/** The most times that one Step may refine the pressure. More would take far longer than a step of a game. */
inline constexpr int32_t MaxWindPressureIterations = 1000;

// The range of the cell size of the wind (m), narrower than the one of every GridSpace,
// since the wind is calculated in float with the cell size and its square.
// Within it, even with MaxWindSpeed on every face, the divergence (up to 6 * MaxWindSpeed / CellSize),
// the square of the cell size and the pressure (up to about 6 * MaxWindSpeed * CellSize) all stay far below the largest float,
// and far above the smallest one. Wind cells are meant to be a few meters.

inline constexpr double MinWindCellSize = 1.0 / 1024.0;
inline constexpr double MaxWindCellSize = 1024.0;

/**
 * The space of the cells of the wind, for the conversions between positions and cells, e.g. to find WindDesc::Cells from a box in the world.
 * The wind has no chunks, so the ChunkShift is 0.
 */
[[nodiscard]] inline core::GridSpace GetWindSpace(double cellSize)
{
    return core::GridSpace{ cellSize, 0 };
}

/**
 * @struct WindDesc
 * @brief The settings of the wind.
 *
 * The values come from external data (UE settings, test code, ...).
 *
 * @note The defaults are intentionally invalid, so a WindDesc whose values were never set fails Validate().
 */
struct WindDesc
{
    /** The edge of one cell (m). A power of two, from MinWindCellSize to MaxWindCellSize. */
    double CellSize = 0.0;

    /**
     * Where the wind is calculated. Not empty, with at most core::CellBoxLayout::MaxCellCount cells.
     * Every cell of it takes memory and time at each step, so make it only as large as needed.
     * The cells at its sides hold the ambient wind (see Wind), so make it a little larger than the place to watch.
     */
    core::CellBox Cells = core::EmptyCellBox;

    /**
     * The time that one Step advances (s). More than 0.
     * It can be long (e.g. half a second): the advection stays stable, but follows the path of the air more roughly.
     */
    double StepSeconds = 0.0;

    /**
     * How many times one Step refines the pressure that keeps the air from piling up or thinning out. 1 to MaxWindPressureIterations.
     * More iterations keep it closer to even, e.g. around obstacles and when the ambient wind changes, and cost more.
     * Each one reaches a cell or two further, so a region many cells across needs many to respond as a whole.
     */
    int32_t PressureIterations = 0;

    /** The wind when the wind is created, until a SetAmbientWindCommand changes it. Each component within MaxWindSpeed. */
    WindVelocity AmbientWind;
};

/** Fails with ErrorCode::InvalidArgument if a value breaks its rule. */
[[nodiscard]] FUDO_WIND_API core::ValidationResult Validate(const WindDesc& desc);
} // namespace fudo::wind
