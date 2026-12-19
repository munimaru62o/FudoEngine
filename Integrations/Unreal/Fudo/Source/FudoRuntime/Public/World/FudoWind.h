// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "fudo/world/World.h"

#include "FudoWind.generated.h"

/**
 * @class UFudoWind
 * @brief The wind of a Fudo world: changes the ambient wind and reads the wind at a location.
 *
 * Get it with UFudoWorldSubsystem::GetWind. A level has wind only if an AFudoWindArea is placed in it.
 * It can be kept in a variable. After the game world ends, its functions do nothing and return the values they return on failure.
 *
 * Usage:
 * @code
 * UFudoWind* wind = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWind();
 * if (wind != nullptr)
 * {
 *     const FVector velocity = wind->FindVelocity(GetActorLocation());   // cm/s
 * }
 * @endcode
 */
UCLASS(BlueprintType)
class FUDORUNTIME_API UFudoWind : public UObject
{
    GENERATED_BODY()

    // Calls Connect and Disconnect, which are private since nothing else may do so
    friend class UFudoWorldSubsystem;

  public:
    /**
     * Queues a new ambient wind (cm/s): the wind that blows into the area from its sides.
     * It is applied when the wind is next calculated (every UFudoSettings::WindStepSeconds).
     * Returns false and logs why if a component is beyond 100000 cm/s (or not a number), or the game world has ended (nothing is queued then).
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Wind")
    bool EnqueueSetAmbientWind(const FVector& Velocity);

    /** The ambient wind (cm/s), as the last calculation of the wind applied it. Zero after the game world has ended. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Wind")
    FVector GetAmbientWind() const;

    /** Whether a location is inside the area of the wind. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Wind")
    bool IsInArea(const FVector& Location) const;

    /**
     * The wind at a location (cm/s), blended from the cells around it, so it changes smoothly as the location moves
     * (e.g. for leaves in the wind). The ambient wind outside the area. Zero in a wind cell that solid terrain fills completely,
     * and after the game world has ended.
     *
     * @note The wind is calculated only every UFudoSettings::WindStepSeconds, and stays the same in between,
     *       so it changes in steps over time.
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Wind")
    FVector FindVelocity(const FVector& Location) const;

  private:
    /** Makes the functions use world, which must have wind and stay valid until Disconnect. */
    void Connect(fudo::world::World& world);

    /** Makes the functions do nothing from now on. Called before the world is destroyed. */
    void Disconnect();

  private:
    /** The world of the subsystem that created this, or null after the game world ended. It always has wind. */
    fudo::world::World* FudoWorld = nullptr;
};
