// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "Bake/FudoTerrainData.h"

#include "fudo/world/World.h"

class UWorld;

/** Turns the collision in the AFudoCaptureAreas of a level into terrain, for the game and for baking in the editor. */
namespace FudoLevelCapture
{
/** The AFudoCaptureAreas of a level. Logs a warning for each one that is rotated. */
TArray<FFudoCaptureAreaDesc> FindAreas(const UWorld& level);

/**
 * Queues edits that turn the collision in the areas into terrain. They are applied at the next step of the world.
 * An area that cannot be captured (e.g. its material is not registered) is skipped, and logged.
 *
 * @param world Must have a terrain.
 * @return The number of areas that were skipped.
 */
int32 Capture(const UWorld& level, TConstArrayView<FFudoCaptureAreaDesc> areas, fudo::world::World& world);
} // namespace FudoLevelCapture
