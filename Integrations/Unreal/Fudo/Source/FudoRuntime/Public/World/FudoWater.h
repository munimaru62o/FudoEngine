// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "fudo/world/World.h"

#include "FudoWater.generated.h"

class UTexture2D;

/**
 * @struct FFudoWaterSurface
 * @brief The water at a location seen from above, from UFudoWater::FindSurface.
 */
USTRUCT(BlueprintType)
struct FUDORUNTIME_API FFudoWaterSurface
{
    GENERATED_BODY()

    /**
     * The height of the water surface (cm). Over dry ground near wet columns, the level of those columns.
     * Toward the center of a dry column, it goes to the height of its ground.
     */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    double Level = 0.0;

    /** cm. */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    double Depth = 0.0;

    /** How fast the water flows (cm/s). Only along X and Y: Z is always 0. */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    FVector Velocity = FVector::ZeroVector;
};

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

    // Calls Connect, Disconnect and Update, which are private since nothing else may do so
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

    /**
     * The water at a location seen from above (its height is not used), blended from the columns around it,
     * so it changes smoothly as the location moves (e.g. for things that float on the water).
     * Near the shore, the level is the level of the water most of the way across the dry column next to it,
     * instead of rising toward its ground (e.g. a cliff next to the water), and is the height of its ground at its center.
     * Returns false and leaves OutSurface as it was outside the area of the water, or after the game world has ended.
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    bool FindSurface(const FVector& Location, FFudoWaterSurface& OutSurface) const;

    /**
     * The water as a texture, to draw it (e.g. with a material that lifts a mesh to the water level).
     * One pixel for each column of the area of the water, over GetSurfaceBounds, as 32-bit floats:
     * R is the water level (cm. Where it is dry, the height of the ground), G the depth (cm), B and A the velocity along X and Y (cm/s).
     * Pixel (0, 0) is at the corner with the smallest X and Y, and the pixels go along X for U and along Y for V.
     * The center of a pixel is the center of its column, so the UV of a location is (location - Min) / Size of GetSurfaceBounds.
     * The area is the box around the chunks of the water, so it may have places without chunks.
     * All four values are 0 there, not the height of the ground.
     *
     * Created at the first call, and updated after each frame that advanced the Fudo world, so a game that never calls this pays nothing.
     * Null if the game world has ended before the first call, or the area has more columns than a texture can have.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    UTexture2D* GetSurfaceTexture();

    /** The area that the surface texture covers, seen from above (cm): from the outer edges of the columns at its corners. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    FBox2D GetSurfaceBounds() const { return SurfaceBounds; }

  private:
    /** Makes the functions use world, which must have water and stay valid until Disconnect. */
    void Connect(fudo::world::World& world);

    /** Makes the functions do nothing from now on. Called before the world is destroyed. */
    void Disconnect();

    /** Brings what this gives to the game up to date with the water. Called after the steps of a frame, before OnStepped. */
    void Update();

  private:
    /** Writes the water into the surface texture, if it was created. */
    void UpdateSurfaceTexture();

  private:
    /** The world of the subsystem that created this, or null after the game world ended. It always has water. */
    fudo::world::World* FudoWorld = nullptr;

    /** The column at the lowest X and Y of the area of the water. Set by Connect. */
    FIntPoint FirstColumn = FIntPoint::ZeroValue;

    /**
     * The number of columns of the area along X and Y, which is the size of the surface texture. Set by Connect.
     * In int64: the box around chunks far apart can have more columns than int32 can count.
     */
    FInt64Point ColumnCounts = FInt64Point::ZeroValue;

    /** Set by Connect. */
    FBox2D SurfaceBounds = FBox2D(ForceInit);

    /** Null until GetSurfaceTexture is called. Kept after the game world ends, with the last water. */
    UPROPERTY()
    TObjectPtr<UTexture2D> SurfaceTexture;
};
