// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "fudo/core/ChunkView.h"
#include "fudo/core/Coord.h"
#include "fudo/core/Material.h"

#include "FudoDebugTerrainView.generated.h"

class UFudoWorldSubsystem;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/**
 * @class AFudoDebugTerrainView
 * @brief Draws every non-empty terrain cell as a cube, colored by its material, to show what the Fudo world holds.
 *
 * Each chunk has one instanced static mesh component per material in it.
 * Update rebuilds only the chunks that changed since the last update, or every chunk when it missed too many changes.
 * Spawned by UFudoDebugTerrainSubsystem, not placed in levels: this module is left out of shipping builds.
 *
 * The cubes use the engine's basic cube and basic shape material, so a project needs no assets of its own for it.
 */
UCLASS(NotPlaceable, Transient)
class AFudoDebugTerrainView : public AActor
{
    GENERATED_BODY()

  public:
    AFudoDebugTerrainView();

  public:
    /** Rebuilds the chunks that changed in the terrain of subsystem since the last call. Does nothing if subsystem has no Fudo world. */
    void Update(const UFudoWorldSubsystem& subsystem);

  private:
    void RebuildAll(const UFudoWorldSubsystem& subsystem);
    void RebuildChunk(const UFudoWorldSubsystem& subsystem, const fudo::core::ChunkView<fudo::core::MaterialId>& chunk);
    void RemoveChunk(const fudo::core::ChunkCoord& chunk);

    /** The color of a material, from its row in the materials table. Made once per material. */
    UMaterialInstanceDynamic* GetMaterialInstance(const UFudoWorldSubsystem& subsystem, int32 materialId);

  private:
    UPROPERTY()
    TObjectPtr<UStaticMesh> CubeMesh;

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
