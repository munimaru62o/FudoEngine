// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "FudoWaterArea.generated.h"

class UBoxComponent;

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
 * The area is read once, when the game world begins play, and every column of it is calculated at each step,
 * so make it only as large as needed. The box is treated as not rotated, since columns are aligned with the axes.
 *
 * @note In a level with World Partition, turn off "Is Spatially Loaded", so the area is loaded when the game world begins play.
 */
UCLASS()
class FUDORUNTIME_API AFudoWaterArea : public AActor
{
    GENERATED_BODY()

  public:
    AFudoWaterArea();

  public:
    /** The box in the world (cm), as if it were not rotated. */
    FBox GetBox() const;

  private:
    /** The area. Not drawn in game and without collision. */
    UPROPERTY(VisibleAnywhere, Category = "Fudo")
    TObjectPtr<UBoxComponent> AreaBox;
};
