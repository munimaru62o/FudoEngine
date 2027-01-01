// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"

#include "FudoLowerWaterSurfaceComponent.generated.h"

class UFudoWater;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;

struct FFudoLowerWaterTile;

/**
 * @struct FFudoLowerWaterPlate
 * @brief The mesh that UFudoLowerWaterSurfaceComponent draws one surface of a chunk with.
 */
USTRUCT()
struct FFudoLowerWaterPlate
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Mesh;

    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> Material;

    /** What the tile of the plate had in the last update (see FFudoLowerWaterTile). Unset while the plate draws nothing. */
    TOptional<FIntVector> Surface;
};

/**
 * @class UFudoLowerWaterSurfaceComponent
 * @brief Draws the water under bridges, in tunnels and in caves, with the same material as the water on top of the ground.
 *
 * Add it to the actor that draws the water on top of the ground (see UFudoWaterParametersComponent), and give it the same material.
 * So a level with that actor always has both, and hiding the actor hides both.
 * It puts a flat mesh on each chunk of the water with such a surface, and moves and removes them as the water and the terrain change.
 * The meshes are at the place of the water, wherever the actor is.
 *
 * The material gets the parameters of UFudoWaterParametersComponent. It has to:
 * - lift the vertices to the level of FudoWaterGetVertex, from whatever height they are at
 * - hide the surface where FudoWaterIsDrawnByOther is true, so it does not cover the surface of the open water at an entrance
 */
UCLASS(ClassGroup = (Fudo), meta = (BlueprintSpawnableComponent))
class FUDORUNTIME_API UFudoLowerWaterSurfaceComponent : public UActorComponent
{
    GENERATED_BODY()

  public:
    UFudoLowerWaterSurfaceComponent();

  public:
    /**
     * Whether a component is one of the meshes that a UFudoLowerWaterSurfaceComponent added to its actor.
     * Their materials get the water from it, so nothing else should set it.
     */
    [[nodiscard]] static bool IsLowerSurfaceMesh(const UActorComponent& component);

  protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

  private:
    /** Brings the plates up to date with the water. Called when play begins, and after the steps of a frame. */
    void UpdatePlates();

    /** Adds a plate that draws nothing yet. */
    void AddPlate();

    /**
     * Puts a plate at the place of its surface.
     *
     * @param chunkSize    The length of a side of a chunk (cm).
     * @param isSurfaceNew Whether the plate drew another surface or none before.
     */
    static void PlacePlate(const FFudoLowerWaterPlate& plate, const FFudoLowerWaterTile& tile, double chunkSize, bool isSurfaceNew);

  public:
    /** How the water looks. It is meant to be the material of the water on top of the ground. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fudo|Water")
    TObjectPtr<UMaterialInterface> Material;

  private:
    /** One vertex for each column of a chunk, and for those next to it. Every plate uses it. */
    UPROPERTY()
    TObjectPtr<UStaticMesh> PlateMesh;

    /** One for each tile of UFudoLowerWaterTextures, in the same order. */
    UPROPERTY(Transient)
    TArray<FFudoLowerWaterPlate> Plates;

    /** The surface texture that the plates have. */
    UPROPERTY()
    TObjectPtr<UTexture2D> SurfaceTexture;

    /** The water that was told that this draws it. Null while this does not. */
    UPROPERTY(Transient)
    TObjectPtr<UFudoWater> DrawnWater;

    FDelegateHandle SteppedHandle;
};
