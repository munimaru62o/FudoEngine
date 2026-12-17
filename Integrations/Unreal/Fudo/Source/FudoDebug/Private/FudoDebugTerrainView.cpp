// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoDebugTerrainView.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "FudoDebugLog.h"
#include "Grid/FudoConversion.h"
#include "Grid/FudoGridLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Settings/FudoMaterialRow.h"
#include "UObject/ConstructorHelpers.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/core/grid/ChangeTracker.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

AFudoDebugTerrainView::AFudoDebugTerrainView()
{
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> material(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    CubeMaterial = material.Object;
}

void AFudoDebugTerrainView::Update(const UFudoWorldSubsystem& subsystem)
{
    const fudo::world::World* world = subsystem.GetFudoWorld();
    if (world == nullptr)
    {
        return;
    }
    const fudo::terrain::Terrain& terrain = *world->GetTerrain();

    const fudo::core::ChangeReadResult result =
        terrain.ForEachChangedChunk(LastSeenRevision, [this, &subsystem](const fudo::terrain::TerrainChunkChange& change) {
        if (change.Kind == fudo::core::ChunkChangeKind::Removed)
        {
            RemoveChunk(change.Coord);
        }
        else
        {
            RebuildChunk(subsystem, *change.View);
        }
    });
    if (result.NeedsFullRebuild)
    {
        RebuildAll(subsystem);
    }
    LastSeenRevision = result.Revision;
}

void AFudoDebugTerrainView::RebuildAll(const UFudoWorldSubsystem& subsystem)
{
    for (const TPair<FIntVector, TMap<int32, TObjectPtr<UInstancedStaticMeshComponent>>>& chunk : ChunkComponents)
    {
        for (const TPair<int32, TObjectPtr<UInstancedStaticMeshComponent>>& component : chunk.Value)
        {
            component.Value->DestroyComponent();
        }
    }
    ChunkComponents.Reset();

    const fudo::terrain::Terrain& terrain = *subsystem.GetFudoWorld()->GetTerrain();
    for (int32 index = 0; index < terrain.GetChunkCount(); ++index)
    {
        RebuildChunk(subsystem, terrain.GetChunkView(index));
    }
}

void AFudoDebugTerrainView::RebuildChunk(const UFudoWorldSubsystem& subsystem, const fudo::core::ChunkView<fudo::terrain::TerrainCell>& chunk)
{
    const fudo::core::GridSpace space = chunk.GetSpace();
    const FFudoGridSpace gridSpace(space);
    // The cube mesh is scaled from its own size to the cell size
    const double cellSize = UFudoGridLibrary::GetCellSize(gridSpace);
    const double scale = cellSize / GetCubeSize();
    const fudo::core::CellCoord firstCell = fudo::core::ChunkToCell(space, chunk.GetCoord());

    TMap<int32, TArray<FTransform>> cubes;
    for (int32 index = 0; index < chunk.GetCellCount(); ++index)
    {
        const fudo::terrain::TerrainCell& cell = chunk.GetAt(index);
        if (cell.Material == fudo::core::EmptyMaterialId)
        {
            continue;
        }
        // A partly filled cell is drawn as a lower cube that stands on the bottom of the cell
        const double fillRatio = fudo::terrain::GetFillRatio(cell.Fill);
        const fudo::core::CellCoord coord = firstCell + fudo::core::IndexToLocal(space, index);
        const FVector center = UFudoGridLibrary::CellToLocation(gridSpace, FudoConversion::FromFudoCell(coord));
        const FVector location = center - FVector(0.0, 0.0, 0.5 * cellSize * (1.0 - fillRatio));
        cubes.FindOrAdd(cell.Material).Emplace(FQuat::Identity, location, FVector(scale, scale, scale * fillRatio));
    }

    TMap<int32, TObjectPtr<UInstancedStaticMeshComponent>>& components = ChunkComponents.FindOrAdd(FudoConversion::FromFudoChunk(chunk.GetCoord()));
    // The components of materials no longer in the chunk are removed
    for (auto it = components.CreateIterator(); it; ++it)
    {
        if (!cubes.Contains(it.Key()))
        {
            it.Value()->DestroyComponent();
            it.RemoveCurrent();
        }
    }
    for (TPair<int32, TArray<FTransform>>& materialCubes : cubes)
    {
        TObjectPtr<UInstancedStaticMeshComponent>& component = components.FindOrAdd(materialCubes.Key);
        if (component == nullptr)
        {
            component = CreateCubes(GetMaterialInstance(subsystem, materialCubes.Key));
        }
        component->ClearInstances();
        component->AddInstances(materialCubes.Value, false, true);
    }
    if (components.IsEmpty())
    {
        ChunkComponents.Remove(FudoConversion::FromFudoChunk(chunk.GetCoord()));
    }
}

void AFudoDebugTerrainView::RemoveChunk(const fudo::core::ChunkCoord& chunk)
{
    TMap<int32, TObjectPtr<UInstancedStaticMeshComponent>> components;
    if (!ChunkComponents.RemoveAndCopyValue(FudoConversion::FromFudoChunk(chunk), components))
    {
        return;
    }
    for (const TPair<int32, TObjectPtr<UInstancedStaticMeshComponent>>& component : components)
    {
        component.Value->DestroyComponent();
    }
}

UMaterialInstanceDynamic* AFudoDebugTerrainView::GetMaterialInstance(const UFudoWorldSubsystem& subsystem, int32 materialId)
{
    TObjectPtr<UMaterialInstanceDynamic>& instance = MaterialInstances.FindOrAdd(materialId);
    if (instance == nullptr)
    {
        instance = UMaterialInstanceDynamic::Create(CubeMaterial, this);
        const FFudoMaterialRow* row = subsystem.FindMaterialRow(materialId);
        if (row == nullptr)
        {
            UE_LOG(LogFudoDebug, Warning, TEXT("The material %d has no row in the materials table, so it is drawn white"), materialId);
        }
        instance->SetVectorParameterValue(ColorParameterName, row != nullptr ? row->Color : FLinearColor::White);
    }
    return instance;
}
