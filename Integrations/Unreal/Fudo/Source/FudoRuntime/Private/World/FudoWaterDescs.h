// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "fudo/sim/water/WaterDesc.h"
#include "fudo/world/World.h"

class UFudoSettings;
class UWorld;

/**
 * @struct FWaterDescs
 * @brief The water of a level, for fudo::world::WorldDesc.
 */
struct FWaterDescs
{
    fudo::sim::WaterDesc Water;
    fudo::world::WaterAreaDesc Area;
};

/**
 * Makes the descs of the water from the project settings and the water area placed in the level.
 * Returns nothing if the level has no water area, or if they cannot be used (logged as an error):
 * the world is then made without water, so the terrain and the wind still work.
 *
 * @param gravity The gravity of the Fudo world (m/s^2), which the water is checked with.
 */
TOptional<FWaterDescs> MakeWaterDescs(const UFudoSettings& settings, UWorld& level, double gravity);
