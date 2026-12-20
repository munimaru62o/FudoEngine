// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <variant>

#include "fudo/core/space/Coord.h"
#include "fudo/sim/wind/WindVelocity.h"

namespace fudo::sim
{
/**
 * @struct SetAmbientWindCommand
 * @brief Changes the ambient wind, e.g. when the weather changes.
 *
 * The edges of the wind take it at the next step, and it blows in from there.
 */
struct SetAmbientWindCommand
{
    /** Each component within MaxWindSpeed. */
    WindVelocity Wind;
};

/**
 * @struct SetWindFanCommand
 * @brief Places a fan that keeps the wind in a box at a velocity until it is removed, e.g. a fan or a vent.
 *
 * Every face of the cells whose centers are inside the box holds the velocity along its axis, at every step.
 * The pressure does not change those faces, so the air around the box flows in and out of it to keep itself even:
 * it is drawn in on one side, and blown out on the other.
 * A closed face (see Wind::SetObstacles) stays closed.
 * A fan with the Id of one already placed replaces it. Where fans overlap, the one with the larger Id wins.
 */
struct SetWindFanCommand
{
    /** Chosen by whoever places the fan, to remove or replace it later. */
    uint32_t Id = 0;
    /** The corner of the box with the smallest X, Y and Z (m). */
    core::WorldPos Min;
    /** The corner with the largest X, Y and Z (m). */
    core::WorldPos Max;
    /** Each component within MaxWindSpeed. */
    WindVelocity Wind;
};

/**
 * @struct RemoveWindFanCommand
 * @brief Removes the fan placed with an Id. Nothing happens if there is none.
 */
struct RemoveWindFanCommand
{
    uint32_t Id = 0;
};

/** Any change of the wind, as Wind queues it. */
using WindCommand = std::variant<SetAmbientWindCommand, SetWindFanCommand, RemoveWindFanCommand>;
} // namespace fudo::sim
