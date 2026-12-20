// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "World/FudoPlacementOwners.h"

#include "fudo/world/World.h"

#include "FudoWind.generated.h"

class UVolumeTexture;

/**
 * @class UFudoWind
 * @brief The wind of a Fudo world: changes the ambient wind, places forces that pull the wind, and reads the wind at a location.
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
 *     // A force pulling the wind in forceBox toward 500 cm/s along X, until this actor is destroyed
 *     wind->AddForce(this, forceBox, FVector(500.0, 0.0, 0.0), 2.0f);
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

    /**
     * Places a force that pulls the wind in Box (cm) toward Velocity (cm/s), from when the wind is next calculated,
     * e.g. the air blown out of a vent, or the air rising over a fire.
     * Rate (1/s) is how fast: at 2, the gap to Velocity shrinks to about 37% in 0.5 seconds without anything else in the way.
     * The air around is drawn in on one side and blown out on the other, and the wind in Box stays slower than Velocity
     * where the air cannot flow freely (e.g. in a closed room).
     * The wind cells are large (UFudoSettings::WindCellSize), so make Box at least one cell across.
     * Where forces overlap, both pull, and the wind ends up between their velocities.
     * It stays until RemoveForce is called with its Id, or until Owner is destroyed (checked after each frame that advanced the world),
     * so an actor that places it in BeginPlay does not have to remove it.
     *
     * Returns the Id of the force (1 or more), or 0 and logs why if Owner is null or being destroyed,
     * Box is not valid, a cell of it is outside the area of the wind or none is inside it,
     * a component of Velocity is beyond 100000 cm/s (or not a number), Rate is not more than 0 and finite, or the game world has ended.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Wind")
    int32 AddForce(UObject* Owner, const FBox& Box, const FVector& Velocity, float Rate);

    /**
     * Removes a force from when the wind is next calculated.
     * Returns false and logs why if ForceId is not a force that is placed, or the game world has ended.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Wind")
    bool RemoveForce(int32 ForceId);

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

    /**
     * The wind as a volume texture, e.g. for Niagara (UFudoNiagaraParametersComponent) or materials.
     * One texel for each wind cell of the area, over GetVelocityBounds, as 32-bit floats:
     * R, G and B are the wind at the center of the cell along X, Y and Z (cm/s). A is not used (0).
     * Texel (0, 0, 0) is at the corner with the smallest X, Y and Z, and the texels go along X, Y and Z for U, V and W.
     * The center of a texel is the center of its cell, so the UVW of a location is (location - Min) / Size of GetVelocityBounds.
     * It is sampled with bilinear filtering between the centers of the cells, and clamped at the sides of the area,
     * so a location outside the area reads the cells at its nearest side.
     * Those cells are near the ambient wind, but not exactly it (their faces toward the inside follow the wind inside),
     * while FindVelocity gives the ambient wind itself outside the area.
     *
     * Created at the first call, and updated after each frame in which the wind was calculated, so a game that never calls this pays nothing.
     * Null if the game world has ended before the first call, or the area has more cells along an axis than a volume texture can have.
     *
     * @note It blends the centers of the cells, while FindVelocity blends their faces, so the two can differ a little.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Wind")
    UVolumeTexture* GetVelocityTexture();

    /** The area that the velocity texture covers (cm): from the outer sides of the cells at its corners. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Wind")
    FBox GetVelocityBounds() const { return VelocityBounds; }

  private:
    /** Makes the functions use world, which must have wind and stay valid until Disconnect. */
    void Connect(fudo::world::World& world);

    /** Makes the functions do nothing from now on. Called before the world is destroyed. */
    void Disconnect();

    /**
     * Brings what this gives to the game up to date with the wind, and removes the forces whose owners are gone.
     * Called after the steps of a frame, before OnStepped.
     */
    void Update();

  private:
    /** Writes the wind into the velocity texture, which must exist, while the game world has not ended. */
    void WriteVelocityTexture();

  private:
    /** The world of the subsystem that created this, or null after the game world ended. It always has wind. */
    fudo::world::World* FudoWorld = nullptr;

    /** The cell at the lowest X, Y and Z of the area of the wind. Set by Connect. */
    FIntVector FirstCell = FIntVector::ZeroValue;

    /**
     * The number of cells of the area along X, Y and Z, which is the size of the velocity texture. Set by Connect.
     * In int64: the box around chunks far apart can have more cells than int32 can count.
     */
    FInt64Vector CellCounts = FInt64Vector::ZeroValue;

    /** Set by Connect. */
    FBox VelocityBounds = FBox(ForceInit);

    /** The revision of the wind (fudo::sim::Wind::GetRevision) that the velocity texture was last written with. */
    uint64 TextureRevision = 0;

    /** Null until GetVelocityTexture is called. Kept after the game world ends, with the last wind. */
    UPROPERTY()
    TObjectPtr<UVolumeTexture> VelocityTexture;

    /** The owners of the forces, by the Ids given to the Fudo world. */
    FFudoPlacementOwners ForceOwners;
};
