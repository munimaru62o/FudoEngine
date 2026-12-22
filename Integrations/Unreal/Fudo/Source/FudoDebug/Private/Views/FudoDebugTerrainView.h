// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Views/FudoDebugView.h"

#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/Coord.h"
#include "fudo/terrain/TerrainCell.h"

#include "FudoDebugTerrainView.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;

/**
 * @class AFudoDebugTerrainView
 * @brief Draws the non-empty terrain cells as cubes, colored by their materials, to show what the Fudo world holds.
 *
 * A cell is drawn as high as it is filled. A cell whose six neighbors are all full cannot be seen, so it is left out:
 * a deep terrain would otherwise have millions of cubes.
 *
 * Each chunk has one instanced static mesh component per material in it.
 * Update rebuilds only the chunks that changed since the last update and the chunks next to them,
 * or every chunk when it missed too many changes.
 */
UCLASS(NotPlaceable, Transient)
class AFudoDebugTerrainView : public AFudoDebugView
{
    GENERATED_BODY()

  public:
    AFudoDebugTerrainView();

  public:
    /**
     * Rebuilds the chunks that changed in the terrain of subsystem since the last call, and the chunks next to them,
     * whose cells at the shared face can be uncovered or covered. Does nothing if subsystem has no Fudo world.
     */
    virtual void Update(const UFudoWorldSubsystem& subsystem) override;

  private:
    void RebuildAll(const UFudoWorldSubsystem& subsystem);

    /** Rebuilds the components of a chunk. Its cells at the faces are drawn or left out by the cells of the chunks next to it. */
    void RebuildChunk(const UFudoWorldSubsystem& subsystem, const fudo::core::ChunkView<fudo::terrain::TerrainCell>& chunk);
    void RemoveChunk(const fudo::core::ChunkCoord& chunk);

    /** The color of a material, from its row in the materials table. Made once per material. */
    UMaterialInstanceDynamic* GetMaterialInstance(const UFudoWorldSubsystem& subsystem, int32 materialId);

  private:
    UPROPERTY()
    TObjectPtr<UMaterialInterface> CubeMaterial;

    UPROPERTY()
    TMap<int32, TObjectPtr<UMaterialInstanceDynamic>> MaterialInstances;

    /**
     * The components of each chunk, by material ID.
     * Not a UPROPERTY (nested maps cannot be): the components are kept alive as components of this actor.
     */
    TMap<FIntVector, TMap<int32, TObjectPtr<UInstancedStaticMeshComponent>>> ChunkComponents;

    /** The terrain revision this view shows. */
    uint64 LastSeenRevision = 0;
};
