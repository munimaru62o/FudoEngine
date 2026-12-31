// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"

#include "FudoNiagaraParametersComponent.generated.h"

class UTexture2D;

/**
 * @class UFudoNiagaraParametersComponent
 * @brief Gives the Niagara systems of its actor the wind and the water of the Fudo world, e.g. for leaves in the wind or things on the water.
 *
 * Add it to an actor with Niagara components. When play begins, each of them whose system has the user parameter
 * FudoWindVelocity gets the wind, and each whose system has FudoWaterSurface gets the water:
 * - FudoWindVelocity (Texture): the velocity texture of the wind (UFudoWind::GetVelocityTexture), for a Volume Texture Sample data interface.
 * - FudoWindBoundsMin (Position) and FudoWindBoundsSize (Vector): the area the texture covers (cm, UFudoWind::GetVelocityBounds).
 *   The UVW of a particle is (Particles.Position - FudoWindBoundsMin) / FudoWindBoundsSize.
 * - FudoWaterSurface (Texture): the surface texture of the water (UFudoWater::GetSurfaceTexture), for a Texture Sample data interface.
 * - FudoWaterBoundsMin (Position, with Z 0) and FudoWaterBoundsSize (Vector 2D): the area the texture covers, seen from above
 *   (cm, UFudoWater::GetSurfaceBounds). The UV of a particle is (Particles.Position.XY - FudoWaterBoundsMin.XY) / FudoWaterBoundsSize.
 * - FudoWaterFullyWetDepth (Float): the depth (cm) from which a column counts fully as wet near the shore (fudo::water::FullyWetDepth).
 *
 * The surface texture only has the water on top of the ground. A system that also has the user parameter FudoWaterLowerPixels
 * gets the water under bridges, in tunnels and in caves too, which FudoWaterChooseLowerPixel of FudoWaterColumns.ush explains how to read:
 * - FudoWaterLowerPixels (Texture): where to find the water under the ground of each column (UFudoLowerWaterTextures::GetPixelsTexture).
 * - FudoWaterLowerSurface (Texture): that water, with the channels of FudoWaterSurface.
 * - FudoWaterLowerHeights (Texture): the heights that water is at.
 *
 * The corners are positions, so Niagara keeps them right far from the origin (Large World Coordinates).
 * The formulas above take Particles.Position in world space, so the emitter has to keep Local Space off (the default),
 * or the system has to transform the position into world space before it samples.
 * The textures are updated with the wind and the water, so the systems keep reading the latest ones.
 *
 * @warning The data interfaces sample the textures only in GPU simulations. In a CPU simulation they give a fixed value.
 */
UCLASS(ClassGroup = (Fudo), meta = (BlueprintSpawnableComponent))
class FUDONIAGARA_API UFudoNiagaraParametersComponent : public UActorComponent
{
    GENERATED_BODY()

  public:
    static const FName WindVelocityParameterName;
    static const FName WindBoundsMinParameterName;
    static const FName WindBoundsSizeParameterName;
    static const FName WaterSurfaceParameterName;
    static const FName WaterBoundsMinParameterName;
    static const FName WaterBoundsSizeParameterName;
    static const FName WaterFullyWetDepthParameterName;
    static const FName WaterLowerPixelsParameterName;
    static const FName WaterLowerSurfaceParameterName;
    static const FName WaterLowerHeightsParameterName;

  public:
    UFudoNiagaraParametersComponent();

  public:
    /**
     * Gives the wind and the water to the Niagara components of the owner, as described in the class.
     * Called when play begins. Call it again after the owner adds Niagara components or changes their systems.
     *
     * @return The number of Niagara components given the wind, the water or both.
     *         A system that reads the wind or the water of a level without it is not given that one (logged, not as a warning,
     *         since a system may read both in a level that has only one of them).
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Niagara")
    int32 UpdateNiagaraComponents();

  protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

  private:
    /** Gives the textures of the water under the ground again if they were replaced. Called after the steps of a frame. */
    void UpdateLowerWater();

  private:
    /** The lower surface texture that the systems have, to see when it is replaced. Null if none of them reads it. */
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> LowerSurfaceTexture;

    FDelegateHandle SteppedHandle;
};
