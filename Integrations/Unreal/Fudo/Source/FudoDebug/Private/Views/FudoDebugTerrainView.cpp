// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Views/FudoDebugTerrainView.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "FudoConversion.h"
#include "FudoDebugLog.h"
#include "Grid/FudoGridLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Settings/FudoMaterialRow.h"
#include "World/FudoWorldSubsystem.h"

#include <optional>

#include "fudo/core/grid/ChangeTracker.h"
#include "fudo/core/space/FaceStep.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

namespace
{
/**
 * Whether the six neighbors of a cell are all full, so no part of the cell can be seen.
 * A partly filled neighbor leaves a part of the cell open (e.g. the top of a full cell under a partly filled one).
 *
 * @param local The cell, inside chunk. Neighbors outside chunk are read from terrain.
 */
bool IsEnclosedByFullCells(
    const fudo::terrain::Terrain& terrain, const fudo::core::ChunkView<fudo::terrain::TerrainCell>& chunk, const fudo::core::CellCoord& local)
{
    const fudo::core::GridSpace space = chunk.GetSpace();
    const int32 lastLocal = fudo::core::GetChunkSizeInCells(space) - 1;
    const fudo::core::CellCoord firstCell = fudo::core::ChunkToCell(space, chunk.GetCoord());
    for (const fudo::core::FaceStep& step : fudo::core::FaceSteps)
    {
        // Inside the chunk by its own view, which is faster than asking the terrain
        fudo::core::CellCoord neighborLocal = local;
        neighborLocal[step.Axis] += step.Delta;
        if (neighborLocal[step.Axis] >= 0 && neighborLocal[step.Axis] <= lastLocal)
        {
            if (chunk.Get(neighborLocal).Fill != fudo::terrain::FullFill)
            {
                return false;
            }
            continue;
        }
        const std::optional<fudo::core::CellCoord> neighbor = fudo::core::TryStep(firstCell + local, step);
        if (!neighbor.has_value() || terrain.GetCell(*neighbor).Fill != fudo::terrain::FullFill)
        {
            return false;
        }
    }
    return true;
}
} // namespace

AFudoDebugTerrainView::AFudoDebugTerrainView()
{
    Cubes.Load();
}

void AFudoDebugTerrainView::Update(const UFudoWorldSubsystem& subsystem)
{
    const fudo::world::World* world = subsystem.GetFudoWorld();
    if (world == nullptr)
    {
        return;
    }
    const fudo::terrain::Terrain& terrain = *world->GetTerrain();

    // The changed chunks and the chunks next to them, each once
    TArray<fudo::core::ChunkCoord> chunksToRebuild;
    TSet<FIntVector> chunkSet;
    const auto addChunk = [&chunksToRebuild, &chunkSet](const fudo::core::ChunkCoord& chunk) {
        bool isAlreadyAdded = false;
        chunkSet.Add(FudoConversion::FromFudoChunk(chunk), &isAlreadyAdded);
        if (!isAlreadyAdded)
        {
            chunksToRebuild.Add(chunk);
        }
    };
    const fudo::core::ChangeReadResult result =
        terrain.ForEachChangedChunk(LastSeenRevision, [this, &addChunk](const fudo::terrain::TerrainChunkChange& change) {
        if (change.Kind == fudo::core::ChunkChangeKind::Removed)
        {
            RemoveChunk(change.Coord);
        }
        addChunk(change.Coord);
        for (const fudo::core::FaceStep& step : fudo::core::FaceSteps)
        {
            if (const std::optional<fudo::core::ChunkCoord> neighbor = fudo::core::TryStep(change.Coord, step); neighbor.has_value())
            {
                addChunk(*neighbor);
            }
        }
    });
    if (result.NeedsFullRebuild)
    {
        RebuildAll(subsystem);
    }
    else
    {
        for (const fudo::core::ChunkCoord& chunk : chunksToRebuild)
        {
            // Nothing for a chunk that does not exist (e.g. a neighbor where nothing was placed)
            if (const std::optional<fudo::core::ChunkView<fudo::terrain::TerrainCell>> view = terrain.FindChunkView(chunk); view.has_value())
            {
                RebuildChunk(subsystem, *view);
            }
        }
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
    const fudo::terrain::Terrain& terrain = *subsystem.GetFudoWorld()->GetTerrain();
    const fudo::core::GridSpace space = chunk.GetSpace();
    const FFudoGridSpace gridSpace(space);
    // The cube mesh is scaled from its own size to the cell size
    const double cellSize = UFudoGridLibrary::GetCellSize(gridSpace);
    const double scale = cellSize / Cubes.GetSize();
    const fudo::core::CellCoord firstCell = fudo::core::ChunkToCell(space, chunk.GetCoord());

    TMap<int32, TArray<FTransform>> cubes;
    for (int32 index = 0; index < chunk.GetCellCount(); ++index)
    {
        const fudo::terrain::TerrainCell& cell = chunk.GetAt(index);
        const fudo::core::CellCoord local = fudo::core::IndexToLocal(space, index);
        if (cell.Material == fudo::core::EmptyMaterialId || IsEnclosedByFullCells(terrain, chunk, local))
        {
            continue;
        }
        // A partly filled cell is drawn as a lower cube that stands on the bottom of the cell
        const double fillRatio = fudo::terrain::GetFillRatio(cell.Fill);
        const fudo::core::CellCoord coord = firstCell + local;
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
            component = Cubes.CreateComponent(*this, GetMaterialInstance(subsystem, materialCubes.Key));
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
        const FFudoMaterialRow* row = subsystem.FindMaterialRow(materialId);
        if (row == nullptr)
        {
            UE_LOG(LogFudoDebug, Warning, TEXT("The material %d has no row in the materials table, so it is drawn white"), materialId);
        }
        instance = Cubes.CreateMaterial(*this, row != nullptr ? row->Color : FLinearColor::White);
    }
    return instance;
}
