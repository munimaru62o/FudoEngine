// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "fudo/sim/wind/Wind.h"
#include "fudo/world/World.h"

class UFudoSettings;
class UWorld;

/**
 * @struct FWindDescs
 * @brief The wind of a level, for fudo::world::WorldDesc.
 */
struct FWindDescs
{
    fudo::sim::WindDesc Wind;
    fudo::world::WindAreaDesc Area;
};

/**
 * Makes the descs of the wind from the project settings and the wind area placed in the level.
 * Returns nothing if the level has no wind area, or if they cannot be used (logged as an error):
 * the world is then made without wind, so the terrain and the water still work.
 */
TOptional<FWindDescs> MakeWindDescs(const UFudoSettings& settings, UWorld& level);
