// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "FudoDebugView.h"

#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/Coord.h"
#include "fudo/terrain/TerrainCell.h"

#include "FudoDebugTerrainView.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;

/**
 * @class AFudoDebugTerrainView
 * @brief Draws every non-empty terrain cell as a cube, colored by its material, to show what the Fudo world holds.
 *
 * Each chunk has one instanced static mesh component per material in it.
 * Update rebuilds only the chunks that changed since the last update, or every chunk when it missed too many changes.
 */
UCLASS(NotPlaceable, Transient)
class AFudoDebugTerrainView : public AFudoDebugView
{
    GENERATED_BODY()

  public:
    AFudoDebugTerrainView();

  public:
    /** Rebuilds the chunks that changed in the terrain of subsystem since the last call. Does nothing if subsystem has no Fudo world. */
    virtual void Update(const UFudoWorldSubsystem& subsystem) override;

  private:
    void RebuildAll(const UFudoWorldSubsystem& subsystem);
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
