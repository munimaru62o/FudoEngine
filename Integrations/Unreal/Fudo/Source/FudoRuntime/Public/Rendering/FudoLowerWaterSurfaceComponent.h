// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"

#include <span>

#include "FudoLowerWaterSurfaceComponent.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;

namespace fudo::sim
{
class Water;
struct LowerSurfaceColumn;
} // namespace fudo::sim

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

    /** The chunk of the surface (X and Y), and which surface of the chunk it is (Z). Unset while the plate draws none. */
    TOptional<FIntVector> Surface;

    /** Whether its surface was found in the last update. */
    bool bIsFound = false;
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

    /** Sets what depends on the size of a chunk, and makes the mesh. Returns false and logs why if the chunks are too large to draw. */
    bool SetUp(const fudo::sim::Water& water);

    /** The plate that draws a surface, or an unused one that draws it from now on. INDEX_NONE if there is no more room in the textures. */
    int32 FindOrAddPlate(const FIntVector& surface);

    /** Adds a plate that draws nothing yet. */
    void AddPlate();

    /** Writes a surface into the pixels of a plate, and puts the plate at the height of its water. */
    void UpdatePlate(int32 index, std::span<const fudo::sim::LowerSurfaceColumn> columns);

    /** Writes the pixels into the textures. Makes larger ones first if there are more plates than fit. */
    void UpdateTextures();

    /** Gives a plate its place in the textures. */
    void SetPlateParameters(int32 index);

    /** The first pixel of a plate in the textures. */
    FIntPoint GetFirstPixel(int32 plate) const { return FIntPoint(plate % PlatesPerRow, plate / PlatesPerRow) * PlateColumns; }

  public:
    /** How the water looks. It is meant to be the material of the water on top of the ground. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fudo|Water")
    TObjectPtr<UMaterialInterface> Material;

  private:
    /** One vertex for each column of a chunk, and for those next to it. Every plate uses it. */
    UPROPERTY()
    TObjectPtr<UStaticMesh> PlateMesh;

    /** They stay when their surfaces go away, for the next ones. */
    UPROPERTY(Transient)
    TArray<FFudoLowerWaterPlate> Plates;

    /** The columns of every plate, like UFudoWater::GetSurfaceTexture. */
    UPROPERTY()
    TObjectPtr<UTexture2D> SurfaceTexture;

    /** The heights in the same columns that other surfaces draw at, like UFudoWater::GetOtherHeightsTexture. */
    UPROPERTY()
    TObjectPtr<UTexture2D> OtherHeightsTexture;

    TMap<FIntVector, int32> PlatesBySurface;

    // The pixels of all plates. Rows are added at the end, so the pixels of a plate stay where they are

    TArray<FLinearColor> SurfacePixels;
    TArray<FVector2f> OtherHeightsPixels;

    FDelegateHandle SteppedHandle;

    /** The columns along one side of a plate in the textures. 0 until SetUp. */
    int32 PlateColumns = 0;

    /** The plates in one row of the textures. */
    int32 PlatesPerRow = 0;

    /** The rows of plates that the textures can have. */
    int32 MaxPlateRows = 0;

    /** The columns along one side of a chunk. */
    int32 ChunkColumns = 0;

    /** cm. */
    double ColumnSize = 0.0;

    /** Whether the limit of the plates was reported already, so it is not at each step. */
    bool bHasReportedFull = false;
};
