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
 * @struct SetWindForceCommand
 * @brief Places a force that pulls the wind in a box toward a velocity until it is removed, e.g. the air blown out of a vent, or the air rising over a fire.
 *
 * At every step, each face of the cells whose centers are inside the box moves toward the velocity along its axis,
 * closing the share 1 - exp(-Rate * step seconds) of the gap. Then the pressure keeps the air even as everywhere else,
 * so the air around the box is drawn in on one side and blown out on the other,
 * and the wind in the box ends up slower than Wind where the air cannot flow freely (e.g. in a closed room).
 * The faces that the pressure does not change stay as they are: closed faces have no wind,
 * and the faces at the edge of the wind hold the ambient wind (see Wind).
 * A force with the Id of one already placed replaces it.
 * Where forces overlap, each pulls in turn in the order of the Ids, so the faces end up between their velocities.
 */
struct SetWindForceCommand
{
    /** Chosen by whoever places the force, to remove or replace it later. */
    uint32_t Id = 0;
    /** The corner of the box with the smallest X, Y and Z (m). */
    core::WorldPos Min;
    /** The corner with the largest X, Y and Z (m). */
    core::WorldPos Max;
    /** The velocity the wind is pulled toward. Each component within MaxWindSpeed. */
    WindVelocity Wind;
    /**
     * How fast the wind is pulled toward Wind (1/s): more than 0 and finite.
     * E.g. at 2, the gap shrinks to about 37% in 0.5 seconds without anything else in the way.
     */
    float Rate = 0.0f;
};

/**
 * @struct RemoveWindForceCommand
 * @brief Removes the force placed with an Id. Nothing happens if there is none.
 */
struct RemoveWindForceCommand
{
    uint32_t Id = 0;
};

/** Any change of the wind, as Wind queues it. */
using WindCommand = std::variant<SetAmbientWindCommand, SetWindForceCommand, RemoveWindForceCommand>;
} // namespace fudo::sim
