// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "fudo/wind/WindDesc.h"

class UFudoSettings;
class UWorld;

/**
 * Makes the desc of the wind, for fudo::world::WorldDesc, from the project settings and the wind area placed in the level.
 * Returns nothing if the level has no wind area, or if they cannot be used (logged as an error):
 * the world is then made without wind, so the terrain and the water still work.
 */
TOptional<fudo::wind::WindDesc> MakeWindDesc(const UFudoSettings& settings, UWorld& level);
