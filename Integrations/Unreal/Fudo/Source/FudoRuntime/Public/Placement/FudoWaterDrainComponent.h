// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Placement/FudoPlacementComponent.h"

#include "FudoWaterDrainComponent.generated.h"

/**
 * @class UFudoWaterDrainComponent
 * @brief A drain, e.g. at the foot of a river: removes all the water on the columns inside its box at every step.
 *
 * Every column whose center is inside the box, seen from above, must be inside the area of the water (AFudoWaterArea).
 * Where there are open spaces under the ground, e.g. under a bridge, it drains every one from the bottom to the top of the box.
 * Elsewhere the height is not used. Where it overlaps a source, the drain wins.
 * See UFudoPlacementComponent for when it is placed, and UFudoWater::AddDrain.
 */
UCLASS(ClassGroup = (Fudo), meta = (BlueprintSpawnableComponent, DisplayName = "Fudo Water Drain"))
class FUDORUNTIME_API UFudoWaterDrainComponent : public UFudoPlacementComponent
{
    GENERATED_BODY()

  public:
    UFudoWaterDrainComponent();

  protected:
    virtual int32 PlaceInFudoWorld(const UFudoWorldSubsystem& subsystem, const FBox& box) override;
    virtual void RemoveFromFudoWorld(const UFudoWorldSubsystem& subsystem, int32 id) override;
};
