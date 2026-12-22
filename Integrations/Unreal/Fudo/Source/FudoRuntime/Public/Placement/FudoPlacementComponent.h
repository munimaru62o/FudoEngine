// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Components/BoxComponent.h"
#include "CoreMinimal.h"

#include "FudoPlacementComponent.generated.h"

class UFudoWorldSubsystem;

/**
 * @class UFudoPlacementComponent
 * @brief A box that places something in the Fudo world while it is in play and active (e.g. a water source).
 *        The derived classes say what.
 *
 * Add one to an actor, then move and scale its box in the viewport.
 * - It is placed when play begins and removed when it ends, or when the component or its actor is destroyed.
 * - Deactivate and Activate remove it and place it again. Turn off Auto Activate to begin play without it.
 * - The box is taken as the box around it in the world, so a rotated box covers a little more.
 *
 * @note Moving or resizing the box during play does not move what it placed until UpdatePlacement is called.
 */
UCLASS(Abstract, HideCategories = (Collision, Navigation, Physics, Rendering, HLOD), ShowCategories = (Activation, "Components|Activation"))
class FUDORUNTIME_API UFudoPlacementComponent : public UBoxComponent
{
    GENERATED_BODY()

  public:
    UFudoPlacementComponent();

  public:
    virtual void Activate(bool bReset = false) override;
    virtual void Deactivate() override;

    /**
     * Places it again where the box is now, with the current values, e.g. after moving the box. The old one is removed at the same time.
     * Does nothing while it is not in play or not active.
     * If it cannot be placed there (e.g. outside the area of the water), the reason is logged, and nothing is placed until the next call.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo")
    void UpdatePlacement();

    /** Whether it is placed now. False if it could not be placed. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    bool IsPlaced() const { return PlacementId != 0; }

  protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    /** Places it over box (cm), owned by this component. Returns its Id, or 0 and logs why if it cannot be placed. */
    virtual int32 PlaceInFudoWorld(const UFudoWorldSubsystem& subsystem, const FBox& box)
        PURE_VIRTUAL(UFudoPlacementComponent::PlaceInFudoWorld, return 0;);

    /** Removes what PlaceInFudoWorld placed. Does nothing if the Fudo world has ended. */
    virtual void RemoveFromFudoWorld(const UFudoWorldSubsystem& subsystem, int32 id) PURE_VIRTUAL(UFudoPlacementComponent::RemoveFromFudoWorld, );

  private:
    void RemovePlacement();

  private:
    /** The Id of what is placed, or 0. */
    int32 PlacementId = 0;
};
