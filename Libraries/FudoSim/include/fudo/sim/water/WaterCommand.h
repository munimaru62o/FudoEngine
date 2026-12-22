// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <variant>

#include "fudo/core/space/Coord.h"

namespace fudo::sim
{
/**
 * @struct AddWaterCommand
 * @brief Adds water once to the column that contains a position, e.g. for a splash or a bucket of water.
 *
 * For water that keeps coming (e.g. a spring), see SetWaterSourceCommand.
 *
 * @note The height of the position is not used: a column has only one body of water, on top of its ground.
 */
struct AddWaterCommand
{
    /**
     * Its height is only used in a column with several layers of water (e.g. on and under a bridge).
     * The water is added to the lowest layer whose ceiling is above it.
     */
    core::WorldPos Position;
    /** The amount of water (m^3). More than 0. */
    float Volume = 0.0f;
};

/**
 * @struct SetWaterSourceCommand
 * @brief Places a source that adds water at every step until it is removed, e.g. a spring at the head of a river.
 *
 * The water is spread evenly over the columns whose centers are inside the box, seen from above (the heights are not used).
 * It adds to the top layer of a column with several layers of water.
 * A source with the Id of one already placed replaces it.
 */
struct SetWaterSourceCommand
{
    /** Chosen by whoever places the source, to remove or replace it later. Sources and drains have Ids of their own. */
    uint32_t Id = 0;
    /** The corner of the box with the smallest X and Y (m). */
    core::WorldPos Min;
    /** The corner with the largest X and Y (m). */
    core::WorldPos Max;
    /** How much water it adds (m^3/s). More than 0. */
    float VolumePerSecond = 0.0f;
};

/**
 * @struct RemoveWaterSourceCommand
 * @brief Removes the source placed with an Id. Nothing happens if there is none.
 */
struct RemoveWaterSourceCommand
{
    uint32_t Id = 0;
};

/**
 * @struct SetWaterDrainCommand
 * @brief Places a drain that removes all the water on its columns at every step until it is removed, e.g. at the foot of a river.
 *
 * Its columns are the ones whose centers are inside the box, seen from above (the heights are not used).
 * It drains only the top layer of a column with several layers of water.
 * A drain with the Id of one already placed replaces it.
 */
struct SetWaterDrainCommand
{
    /** Chosen by whoever places the drain, as for SetWaterSourceCommand. */
    uint32_t Id = 0;
    /** The corner of the box with the smallest X and Y (m). */
    core::WorldPos Min;
    /** The corner with the largest X and Y (m). */
    core::WorldPos Max;
};

/**
 * @struct RemoveWaterDrainCommand
 * @brief Removes the drain placed with an Id. Nothing happens if there is none.
 */
struct RemoveWaterDrainCommand
{
    uint32_t Id = 0;
};

/** Any change of the water, as Water queues it. */
using WaterCommand = std::variant<AddWaterCommand, SetWaterSourceCommand, RemoveWaterSourceCommand, SetWaterDrainCommand, RemoveWaterDrainCommand>;
} // namespace fudo::sim
