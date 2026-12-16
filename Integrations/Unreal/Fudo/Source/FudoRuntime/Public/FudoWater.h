// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "fudo/world/World.h"

#include "FudoWater.generated.h"

/**
 * @class UFudoWater
 * @brief The water of a Fudo world: adds water and reads it.
 *
 * Get it with UFudoWorldSubsystem::GetWater. A level has water only if an AFudoWaterArea is placed in it.
 * It can be kept in a variable. After the game world ends, its functions do nothing and return the values they return on failure.
 *
 * Usage:
 * @code
 * UFudoWater* water = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWater();
 * if (water != nullptr && water->IsInArea(location))
 * {
 *     water->EnqueueAdd(location, 2.0f);   // 2 cubic meters, applied at the next step
 * }
 * @endcode
 */
UCLASS(BlueprintType)
class FUDORUNTIME_API UFudoWater : public UObject
{
    GENERATED_BODY()

    // Calls Connect and Disconnect, which are private since nothing else may do so
    friend class UFudoWorldSubsystem;

  public:
    /**
     * Queues water to add at a location (cm). It is applied at the next step.
     * The height of the location is not used: the water goes on top of the ground there.
     * Returns false and logs why if the location is outside the area of the water, CubicMeters is not more than 0 or far too large,
     * or the game world has ended (nothing is queued then).
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    bool EnqueueAdd(const FVector& Location, float CubicMeters);

    /** Whether water can be at a location: it is inside the area of the water, seen from above. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    bool IsInArea(const FVector& Location) const;

    /** The depth of the water at a location, seen from above, in centimeters. 0 outside the area of the water. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    double GetDepth(const FVector& Location) const;

    /** Whether a location is in the water: at or above the ground and below the water level. False outside the area of the water. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    bool IsUnderwater(const FVector& Location) const;

  private:
    /** Makes the functions use world, which must have water and stay valid until Disconnect. */
    void Connect(fudo::world::World& world);

    /** Makes the functions do nothing from now on. Called before the world is destroyed. */
    void Disconnect();

  private:
    /** The world of the subsystem that created this, or null after the game world ended. It always has water. */
    fudo::world::World* FudoWorld = nullptr;
};
