// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "FudoArea.generated.h"

class UBoxComponent;

/**
 * @class AFudoArea
 * @brief A box placed in a level that tells the Fudo world where to do something. The derived classes say what.
 *
 * Move and scale the box in the viewport.
 * It is treated as not rotated, since cells are aligned with the axes.
 * The areas are read once, when the game world begins play.
 *
 * @note In a level with World Partition, turn off "Is Spatially Loaded", so the area is loaded when the game world begins play.
 */
UCLASS(Abstract)
class FUDORUNTIME_API AFudoArea : public AActor
{
    GENERATED_BODY()

  public:
    AFudoArea();

  public:
    /** The box in the world (cm), as if it were not rotated. Logs a warning if the actor is rotated. */
    FBox GetBox() const;

  protected:
    /** The area. Not drawn in game and without collision. */
    UPROPERTY(VisibleAnywhere, Category = "Fudo")
    TObjectPtr<UBoxComponent> AreaBox;
};
