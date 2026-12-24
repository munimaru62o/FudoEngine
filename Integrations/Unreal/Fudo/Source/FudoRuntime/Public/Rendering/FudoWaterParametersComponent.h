// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"

#include "FudoWaterParametersComponent.generated.h"

/**
 * @class UFudoWaterParametersComponent
 * @brief Gives the materials of its actor's meshes the water of the Fudo world, to draw it.
 *
 * Add it to an actor with meshes whose materials read the water. When play begins, each material slot of the actor's mesh components
 * whose material has the texture parameter FudoWaterSurface gets a dynamic material instance with:
 * - FudoWaterSurface (Texture Object parameter): the surface texture of the water (UFudoWater::GetSurfaceTexture).
 * - FudoWaterBounds (Vector parameter): the area the texture covers, seen from above (cm): the corner with the smallest X and Y in
 *   R and G, and the size in B and A.
 * - FudoWaterFullyWetDepth (Scalar parameter): the depth (cm) from which a column counts fully as wet near the shore
 *   (fudo::sim::FullyWetDepth). Give it to the functions of FudoWater.ush that take a fullyWetDepth,
 *   so the shore that is drawn counts a column as wet from the same depth as UFudoWater::FindSurface does.
 *   Only this depth is shared: how the level near the shore is found differs, so the two can differ a little there.
 * - FudoWaterOtherHeights (Texture Object parameter, optional): the heights that UFudoLowerWaterSurfaceComponent draws the water at
 *   (UFudoWater::GetOtherHeightsTexture).
 *   Hide the surface where FudoWaterIsDrawnByOther of FudoWater.ush is true, so the two do not cover each other at the entrance of a tunnel.
 * The texture stays the same object while the water is updated, so the materials keep reading the latest water.
 *
 * The material reads the water with the functions of the shader file /Plugin/Fudo/FudoWater.ush, in a Custom node.
 * The mesh and how the water looks are left to the game: Fudo only gives the water.
 *
 * Usage, for an actor that makes its mesh when play begins:
 * @code
 * void AMyWaterSurface::BeginPlay()
 * {
 *     Super::BeginPlay();
 *     Surface->CreateMeshSection_LinearColor(0, ...);
 *     WaterParameters->UpdateMaterials();   // The mesh has its material slot only now
 * }
 * @endcode
 */
UCLASS(ClassGroup = (Fudo), meta = (BlueprintSpawnableComponent))
class FUDORUNTIME_API UFudoWaterParametersComponent : public UActorComponent
{
    GENERATED_BODY()

  public:
    static const FName SurfaceParameterName;
    static const FName OtherHeightsParameterName;
    static const FName BoundsParameterName;
    static const FName FullyWetDepthParameterName;

  public:
    UFudoWaterParametersComponent();

  public:
    /**
     * Gives the water to the materials of the owner's mesh components, as described in the class.
     * Called when play begins. Call it again after the owner changes its meshes or their materials,
     * e.g. after it makes a mesh in its BeginPlay (after the components' BeginPlay).
     * A slot that already has a dynamic material instance keeps it.
     * The meshes of a UFudoLowerWaterSurfaceComponent are left out, since it gives them the water that they draw.
     *
     * @return The number of material slots given the water.
     *         0 if the level has no water (logged as a warning), or no material has the parameter FudoWaterSurface.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Water")
    int32 UpdateMaterials();

  protected:
    virtual void BeginPlay() override;
};
