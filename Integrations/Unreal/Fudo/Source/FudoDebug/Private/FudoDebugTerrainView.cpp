// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoDebugTerrainView.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "FudoConversion.h"
#include "FudoDebugLog.h"
#include "FudoGridLibrary.h"
#include "FudoMaterialRow.h"
#include "FudoWorldSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

#include "fudo/core/ChangeTracker.h"
#include "fudo/core/GridSpace.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

namespace
{
/** The vector parameter of the engine's basic shape material that sets its color. */
const FName ColorParameterName(TEXT("Color"));

FIntVector ToChunkKey(const fudo::core::ChunkCoord& chunk)
{
    return FIntVector(chunk.X, chunk.Y, chunk.Z);
}
} // namespace

AFudoDebugTerrainView::AFudoDebugTerrainView()
{
    PrimaryActorTick.bCanEverTick = false;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

    static ConstructorHelpers::FObjectFinder<UStaticMesh> cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> material(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    CubeMesh = cube.Object;
    CubeMaterial = material.Object;
}

void AFudoDebugTerrainView::Update(const UFudoWorldSubsystem& subsystem)
{
    const fudo::world::World* world = subsystem.GetFudoWorld();
    if (world == nullptr || CubeMesh == nullptr || CubeMaterial == nullptr)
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

void AFudoDebugTerrainView::RebuildChunk(const UFudoWorldSubsystem& subsystem, const fudo::core::ChunkView<fudo::core::MaterialId>& chunk)
{
    const fudo::core::GridSpace space = chunk.GetSpace();
    const FFudoGridSpace gridSpace(space);
    // The cube mesh is scaled from its own size to the cell size
    const double scale = UFudoGridLibrary::GetCellSize(gridSpace) / CubeMesh->GetBoundingBox().GetSize().X;
    const fudo::core::CellCoord firstCell = fudo::core::ChunkToCell(space, chunk.GetCoord());

    TMap<int32, TArray<FTransform>> cubes;
    for (int32 index = 0; index < chunk.GetCellCount(); ++index)
    {
        const fudo::core::MaterialId material = chunk.GetAt(index);
        if (material == fudo::core::EmptyMaterialId)
        {
            continue;
        }
        const fudo::core::CellCoord cell = firstCell + fudo::core::IndexToLocal(space, index);
        const FVector location = UFudoGridLibrary::CellToLocation(gridSpace, FudoConversion::FromFudoCell(cell));
        cubes.FindOrAdd(material).Emplace(FQuat::Identity, location, FVector(scale));
    }

    TMap<int32, TObjectPtr<UInstancedStaticMeshComponent>>& components = ChunkComponents.FindOrAdd(ToChunkKey(chunk.GetCoord()));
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
            component = NewObject<UInstancedStaticMeshComponent>(this);
            component->SetStaticMesh(CubeMesh);
            component->SetMaterial(0, GetMaterialInstance(subsystem, materialCubes.Key));
            component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            component->SetupAttachment(RootComponent);
            component->RegisterComponent();
        }
        component->ClearInstances();
        component->AddInstances(materialCubes.Value, false, true);
    }
    if (components.IsEmpty())
    {
        ChunkComponents.Remove(ToChunkKey(chunk.GetCoord()));
    }
}

void AFudoDebugTerrainView::RemoveChunk(const fudo::core::ChunkCoord& chunk)
{
    TMap<int32, TObjectPtr<UInstancedStaticMeshComponent>> components;
    if (!ChunkComponents.RemoveAndCopyValue(ToChunkKey(chunk), components))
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
