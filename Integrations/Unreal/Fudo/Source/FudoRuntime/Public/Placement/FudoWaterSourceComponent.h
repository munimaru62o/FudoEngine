// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Placement/FudoPlacementComponent.h"

#include "FudoWaterSourceComponent.generated.h"

/**
 * @class UFudoWaterSourceComponent
 * @brief A source of water, e.g. a spring at the head of a river: adds water at every step over the columns inside its box.
 *
 * Every column whose center is inside the box, seen from above, must be inside the area of the water (AFudoWaterArea).
 * Where there are open spaces under the ground, e.g. under a bridge, the height of the middle of the box chooses the one it adds to.
 * Elsewhere the height is not used. See UFudoPlacementComponent for when it is placed, and UFudoWater::AddSource.
 */
UCLASS(ClassGroup = (Fudo), meta = (BlueprintSpawnableComponent, DisplayName = "Fudo Water Source"))
class FUDORUNTIME_API UFudoWaterSourceComponent : public UFudoPlacementComponent
{
    GENERATED_BODY()

  public:
    UFudoWaterSourceComponent();

  public:
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    float GetCubicMetersPerSecond() const { return CubicMetersPerSecond; }

    /** Changes how much water it adds, from the next step. */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    void SetCubicMetersPerSecond(float NewCubicMetersPerSecond);

  protected:
    virtual int32 PlaceInFudoWorld(const UFudoWorldSubsystem& subsystem, const FBox& box) override;
    virtual void RemoveFromFudoWorld(const UFudoWorldSubsystem& subsystem, int32 id) override;

  protected:
    /** How much water it adds in all, spread evenly over the columns (cubic meters per second). More than 0. */
    UPROPERTY(EditAnywhere, Category = "Fudo", meta = (ClampMin = "0.001"))
    float CubicMetersPerSecond = 1.0f;
};
