// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Areas/FudoArea.h"
#include "CoreMinimal.h"

#include "FudoWaterArea.generated.h"

/**
 * @class AFudoWaterArea
 * @brief Where the Fudo world of a level has water. A level without one has no water.
 *
 * Place one in a level, then move and scale its box in the viewport.
 * - Seen from above, the area is every water chunk that the box touches, so it can reach past the box by up to one chunk.
 *   Water does not flow out of it, as if there were a wall around it.
 * - The bottom of the box is the ground where the terrain has nothing solid above it. Terrain below the bottom is not seen by the water.
 * - The top of the box is not used.
 *
 * A game can derive from it, e.g. to add the first water itself.
 *
 * Every column of the area takes up memory, and those with water around are calculated at each step, so make it only as large as needed.
 *
 * @note A level with more than one, or with one that cannot be used (e.g. too large, or with the water settings not valid),
 *       logs an error and has no water. The rest of the Fudo world (e.g. the terrain) still works.
 */
UCLASS()
class FUDORUNTIME_API AFudoWaterArea : public AFudoArea
{
    GENERATED_BODY()

  public:
    AFudoWaterArea();
};
