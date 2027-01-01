// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "World/FudoPlacements.h"

#include "fudo/world/World.h"

#include "FudoWater.generated.h"

class UFudoLowerWaterTextures;
class UFudoTopWaterTextures;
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
     * The height of the water surface (cm). For the level over dry ground, see UFudoWater::FindSurface.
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
 * @struct FFudoWaterfall
 * @brief A place where water falls over an edge, as wide as one column of the water, from UFudoWater::FindWaterfalls.
 */
USTRUCT(BlueprintType)
struct FUDORUNTIME_API FFudoWaterfall
{
    GENERATED_BODY()

    /** The middle of the edge, at the height of the ground that the water leaves (cm). */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    FVector Location = FVector::ZeroVector;

    /** The way that the water goes over the edge: along X or Y, with a length of 1. */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    FVector Direction = FVector::ForwardVector;

    /** The width of the edge, which is the size of a column (cm). */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    double Width = 0.0;

    /** The depth of the water over the edge (cm). */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    double Depth = 0.0;

    /** The height that the water falls to (cm): the level of the water below, or the ground if it is dry. */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    double LowerLevel = 0.0;

    /**
     * How fast the water goes over the edge (cm/s). 0 where it is thinner than 1 mm.
     * Often faster than real water, since the whole drop drives the flow over the edge. Limit it to draw the fall.
     */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    double Speed = 0.0;

    /** How much water falls. More than 0. */
    UPROPERTY(BlueprintReadOnly, Category = "Fudo|Water")
    float CubicMetersPerSecond = 0.0f;
};

/**
 * @class UFudoWater
 * @brief The water of a Fudo world: adds water, places sources and drains, and reads it.
 *
 * Get it with UFudoWorldSubsystem::GetWater. A level has water only if an AFudoWaterArea is placed in it.
 * It can be kept in a variable. After the game world ends, its functions do nothing and return the values they return on failure.
 *
 * Water also flows under bridges and through tunnels of the terrain. Where there are such open spaces under the ground,
 * the height of a location chooses the water: that of the lowest space whose ceiling is above the location.
 * So a location on a bridge is about the water there, and one under it about the water under it.
 * Sources and drains choose it with the heights of their boxes. Elsewhere, heights are not used to choose.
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
     * Returns false and logs why if the location is outside the area of the water, CubicMeters is not more than 0 or far too large,
     * or the game world has ended (nothing is queued then).
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    bool EnqueueAdd(const FVector& Location, float CubicMeters);

    /**
     * Places a source that adds water at every step from the next one, e.g. a spring at the head of a river.
     * The water is spread evenly over the columns whose centers are inside Box (cm), seen from above.
     * Where there are open spaces under the ground, e.g. under a bridge, the height of the middle of Box chooses the one it goes to,
     * again at every step, so it follows the ground as it is dug.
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
     * and the top of the ground only if Box reaches above the ceiling of the highest space.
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
     * Near the shore, the level is that of the water most of the way to the center of a dry column (e.g. a cliff next to the water).
     * At its center, it is the height of its ground. The water under a bridge does not mix with the water on it.
     * Returns false and leaves OutSurface as it was outside the area of the water, or after the game world has ended.
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    bool FindSurface(const FVector& Location, FFudoWaterSurface& OutSurface) const;

    /**
     * Finds every place in the area where water falls over an edge into water or onto ground that is at least MinDrop lower (cm),
     * e.g. to draw waterfalls: Fudo does not calculate the fall, so the water is at once below. Also in caves and out of tunnels.
     * A wide waterfall gives one element for each column along its edge. They only change with a step of the world.
     *
     * OutWaterfalls is emptied first. It stays empty after the game world has ended.
     * Even the thinnest flow counts, e.g. down a steep slope, so leave out what is too little to see by CubicMetersPerSecond.
     * It visits all the water of the area, so call it at most once per frame.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    void FindWaterfalls(double MinDrop, TArray<FFudoWaterfall>& OutWaterfalls) const;

    /**
     * The water as a texture, to draw it (e.g. with a material that lifts a mesh to the water level).
     * One pixel for each column of the area of the water, over GetSurfaceBounds, as 32-bit floats:
     * R is the water level (cm. Where it is dry, the height of the ground), G the depth (cm), B and A the velocity along X and Y (cm/s).
     * Pixel (0, 0) is at the corner with the smallest X and Y, and the pixels go along X for U and along Y for V.
     * The center of a pixel is the center of its column, so the UV of a location is (location - Min) / Size of GetSurfaceBounds.
     * It only has the water on top of the highest ground. UFudoLowerWaterSurfaceComponent draws the rest.
     *
     * Created at the first call, and updated after each frame that advanced the Fudo world, so a game that never calls this pays nothing.
     * Null if the game world has ended, or the area has more columns than a texture can have.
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
     * Tells that something starts to draw the water under the top of the ground, for GetOtherHeightsTexture.
     * Each call needs one of EndDrawingLowerSurface later. UFudoLowerWaterSurfaceComponent calls them.
     */
    void BeginDrawingLowerSurface();

    /** Tells that something that called BeginDrawingLowerSurface stops to draw. There can still be others that go on. */
    void EndDrawingLowerSurface();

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
     * The depth (cm) from which a column counts fully as wet near the shore (fudo::water::FullyWetDepth).
     * For the functions of FudoWater.ush that take a fullyWetDepth.
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Water")
    static float GetFullyWetDepth();

  private:
    /**
     * Makes the functions use world, which must have water and stay valid until Disconnect.
     *
     * @param area The one that world was created with.
     */
    void Connect(fudo::world::World& world, const fudo::world::WaterAreaDesc& area);

    /** Makes the functions do nothing from now on. Called before the world is destroyed. */
    void Disconnect();

    /**
     * Brings what this gives to the game up to date with the water, and removes the sources and the drains whose owners are gone.
     * Called after the steps of a frame, before OnStepped.
     */
    void Update();

  private:
    /** Removes the sources and the drains whose owners are gone. */
    void RemoveGonePlacements();

  private:
    /** Always has water. Null after the game world ended. */
    fudo::world::World* FudoWorld = nullptr;

    /** The column at the lowest X and Y of the area of the water. Set by Connect. */
    FIntPoint FirstColumn = FIntPoint::ZeroValue;

    /**
     * The number of columns of the area along X and Y, which is the size of the surface texture. Set by Connect.
     * In int64: a very large area can have more columns than int32 can count.
     */
    FInt64Point ColumnCounts = FInt64Point::ZeroValue;

    /** Set by Connect. */
    FBox2D SurfaceBounds = FBox2D(ForceInit);

    /** Null until GetSurfaceTexture is called, and after the game world has ended. */
    UPROPERTY()
    TObjectPtr<UFudoTopWaterTextures> TopTextures;

    /** Null until GetLowerTextures is called, and after the game world has ended. */
    UPROPERTY()
    TObjectPtr<UFudoLowerWaterTextures> LowerTextures;

    FFudoPlacements Sources;

    /** With Ids of their own. */
    FFudoPlacements Drains;
};
