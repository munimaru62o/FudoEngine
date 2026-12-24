// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "World/FudoPlacements.h"

#include "fudo/sim/water/WaterVelocity.h"
#include "fudo/world/World.h"

#include "FudoWater.generated.h"

class UFudoLowerWaterTextures;
class UTexture2D;

/**
 * @struct FFudoWaterSurface
 * @brief The water at a location, from UFudoWater::FindSurface.
 */
USTRUCT(BlueprintType)
struct FUDORUNTIME_API FFudoWaterSurface
{
    GENERATED_BODY()

    /**
     * The height of the water surface (cm). Over dry ground near wet columns, the level of those columns.
     * Toward the center of a dry column, it goes to the height of its ground.
     * Above the ceiling in a tunnel that is full of water under pressure.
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
 * @brief The water of a Fudo world: adds water, places sources and drains, and reads it.
 *
 * Get it with UFudoWorldSubsystem::GetWater. A level has water only if an AFudoWaterArea is placed in it.
 * It can be kept in a variable. After the game world ends, its functions do nothing and return the values they return on failure.
 * Water also flows under bridges and through tunnels of the terrain. Where there are such open spaces under the ground,
 * the height of a location chooses the water: that of the lowest space whose ceiling is above the location.
 * So a location on a bridge is about the water there, and one under it about the water under it.
 * Sources and drains choose it with the heights of their boxes. The surface texture is only about the water on top of the highest ground,
 * and UFudoLowerWaterSurfaceComponent draws the rest.
 *
 * Usage:
 * @code
 * UFudoWater* water = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWater();
 * if (water != nullptr)
 * {
 *     if (water->IsInArea(location))
 *     {
 *         water->EnqueueAdd(location, 2.0f);   // 2 cubic meters, applied at the next step
 *     }
 *     // A spring of 0.5 cubic meters per second, until this actor is destroyed
 *     water->AddSource(this, springBox, 0.5f);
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
     * Where there are open spaces under the ground, the height of the location chooses the one it goes to.
     * Elsewhere it goes on top of the ground, whatever the height is.
     * Returns false and logs why if the location is outside the area of the water, CubicMeters is not more than 0 or far too large,
     * or the game world has ended (nothing is queued then).
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    bool EnqueueAdd(const FVector& Location, float CubicMeters);

    /**
     * Places a source that adds water at every step from the next one, e.g. a spring at the head of a river.
     * The water is spread evenly over the columns whose centers are inside Box (cm), seen from above.
     * Where there are open spaces under the ground, e.g. under a bridge, the height of the middle of Box chooses the one it goes to,
     * again at every step, so it follows the ground as it is dug. Elsewhere it goes on top of the ground, whatever the height is.
     * It stays until RemoveSource is called with its Id, or until Owner is destroyed (checked after each frame that advanced the world),
     * so an actor that places it in BeginPlay does not have to remove it.
     *
     * Returns the Id of the source (1 or more), or 0 and logs why if Owner is null or being destroyed,
     * Box is not valid, a column of it is outside the area of the water or none is inside it,
     * CubicMetersPerSecond is not more than 0 or far too large, or the game world has ended.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    int32 AddSource(UObject* Owner, const FBox& Box, float CubicMetersPerSecond);

    /** Removes a source from the next step. Returns false and logs why if SourceId is not a source that is placed, or the game world has ended. */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    bool RemoveSource(int32 SourceId);

    /**
     * Places a drain that removes all the water on its columns at every step from the next one, e.g. at the foot of a river.
     * Where there are open spaces under the ground, it drains every one from the bottom to the top of Box, again at every step,
     * and the top of the ground only if Box reaches above the ceiling of the highest space. Elsewhere the height of Box is not used.
     * Where it overlaps a source, the drain wins. The columns, Owner and the return value are the same as for AddSource.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    int32 AddDrain(UObject* Owner, const FBox& Box);

    /** Removes a drain from the next step. Returns false and logs why if DrainId is not a drain that is placed, or the game world has ended. */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    bool RemoveDrain(int32 DrainId);

    /** Whether water can be at a location: it is inside the area of the water, seen from above. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    bool IsInArea(const FVector& Location) const;

    /**
     * The depth of the water at a location, from the floor to the water level, in centimeters. 0 outside the area of the water.
     * More than the height of the space in a tunnel that is full of water under pressure.
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    double GetDepth(const FVector& Location) const;

    /** Whether a location is in the water: at or above the floor and below the water level. False outside the area of the water. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    bool IsUnderwater(const FVector& Location) const;

    /**
     * The water at a location, blended from the columns around it,
     * so it changes smoothly as the location moves (e.g. for things that float on the water).
     * Near the shore, the level is the level of the water most of the way across the dry column next to it,
     * instead of rising toward its ground (e.g. a cliff next to the water), and is the height of its ground at its center.
     * The water goes on smoothly from a river to under a bridge, and does not mix with the water on the bridge.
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

    /**
     * The heights in each column of the surface texture where the surface of the water on top of the ground must not be drawn,
     * since a UFudoLowerWaterSurfaceComponent draws the water there: in the open spaces under the ground, and right in front of their entrances.
     * R is the lowest and G the highest (cm), as 32-bit floats. R is above G where there are no such heights,
     * which is everywhere in a level without a UFudoLowerWaterSurfaceComponent.
     * It is for FudoWaterIsDrawnByOther of FudoWater.ush.
     *
     * Created at the first call, and updated after a frame in which the ground changed.
     * Null where GetSurfaceTexture is.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    UTexture2D* GetOtherHeightsTexture();

    /**
     * Tells whether something draws the water under the top of the ground, for GetOtherHeightsTexture.
     * UFudoLowerWaterSurfaceComponent calls it.
     */
    void SetLowerSurfaceDrawn(bool isDrawn);

    /**
     * The water under bridges, in tunnels and in caves as textures, which GetSurfaceTexture does not have.
     * UFudoLowerWaterSurfaceComponent draws them, and UFudoNiagaraParametersComponent gives them to Niagara.
     *
     * Created at the first call, and updated after each frame that advanced the Fudo world, so a game that never needs this pays nothing.
     * Null where GetSurfaceTexture is, or if the chunks of the water are too large for it (logged).
     */
    UFudoLowerWaterTextures* GetLowerTextures();

    /** The area that the surface texture covers, seen from above (cm): from the outer edges of the columns at its corners. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    FBox2D GetSurfaceBounds() const { return SurfaceBounds; }

    /**
     * The depth (cm) from which a column counts fully as wet near the shore (fudo::sim::FullyWetDepth).
     * For what draws the surface texture: give it to the functions of FudoWater.ush that take a fullyWetDepth.
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    static float GetFullyWetDepth();

  private:
    /** Makes the functions use world, which must have water and stay valid until Disconnect. */
    void Connect(fudo::world::World& world);

    /** Makes the functions do nothing from now on. Called before the world is destroyed. */
    void Disconnect();

    /**
     * Brings what this gives to the game up to date with the water, and removes the sources and the drains whose owners are gone.
     * Called after the steps of a frame, before OnStepped.
     */
    void Update();

  private:
    /** Writes the water that changed since the last time into the surface texture, if it was created. The first time, all of it. */
    void UpdateSurfaceTexture();

    /**
     * Writes the water of a chunk into pixels for the surface texture.
     *
     * @param pixels     Those of the columns from firstColumn on.
     * @param width      The number of columns along X in pixels.
     * @param velocities Only to not allocate them for each chunk: one for each column of a chunk.
     */
    void WriteSurfacePixels(int32 chunk, const FIntPoint& firstColumn, int32 width, TArrayView<FLinearColor> pixels,
        TArrayView<fudo::sim::WaterVelocity> velocities) const;

    /** Writes the heights that the lower surfaces are drawn at into their texture, if it was created. */
    void WriteOtherHeightsTexture();

    /** Removes the sources and the drains whose owners are gone. */
    void RemoveGonePlacements();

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

    /**
     * The index in the water of the chunk at each place of the area, along X first, then Y. INDEX_NONE where there is none.
     * Set when SurfaceTexture is created. The chunks are all created with the world.
     */
    TArray<int32> ChunkIndices;

    /** The revision of the water that SurfaceTexture was last written from. 0 before the first time. */
    uint64 SurfaceRevision = 0;

    /** Null until GetOtherHeightsTexture is called. */
    UPROPERTY()
    TObjectPtr<UTexture2D> OtherHeightsTexture;

    /** Null until GetLowerTextures is called. */
    UPROPERTY()
    TObjectPtr<UFudoLowerWaterTextures> LowerTextures;

    /** The ground revision of the water that OtherHeightsTexture was written from. */
    uint64 OtherHeightsRevision = 0;

    /** Set by SetLowerSurfaceDrawn. */
    bool IsLowerSurfaceDrawn = false;

    FFudoPlacements Sources;

    /** With Ids of their own. */
    FFudoPlacements Drains;
};
