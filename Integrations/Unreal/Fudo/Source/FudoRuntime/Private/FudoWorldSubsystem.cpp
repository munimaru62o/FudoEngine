// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoWorldSubsystem.h"

#include <string>
#include <vector>

#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "FudoMaterialRow.h"
#include "FudoSettings.h"

#include "fudo/core/CellBox.h"
#include "fudo/core/CellTraversal.h"
#include "fudo/core/GridSpace.h"
#include "fudo/core/Material.h"
#include "fudo/core/Result.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Terrain.h"

namespace
{
/** Logs a failure of the core, with what was being done. */
void LogFudoError(const TCHAR* action, const fudo::core::Error& error)
{
    UE_LOG(LogFudo,
        Error,
        TEXT("%s: %s (%s)"),
        action,
        error.Message != nullptr ? UTF8_TO_TCHAR(error.Message) : TEXT(""),
        UTF8_TO_TCHAR(fudo::core::ToString(error.Code)));
}

/**
 * The materials of a DataTable, converted for the core.
 * Each MaterialDef's Name points into Names, so the two are kept together until the world is created.
 */
struct FConvertedMaterials
{
    fudo::core::MaterialDef EmptyMaterial;
    std::vector<fudo::core::MaterialDef> Materials;
    std::vector<std::string> Names;
};

/** Converts the rows of a materials table. Logs why and returns false if a row cannot be converted. */
bool ConvertMaterials(const UDataTable& table, FConvertedMaterials& out)
{
    if (table.GetRowStruct() == nullptr || !table.GetRowStruct()->IsChildOf(FFudoMaterialRow::StaticStruct()))
    {
        UE_LOG(LogFudo, Error, TEXT("The materials table %s does not have FudoMaterialRow rows"), *table.GetPathName());
        return false;
    }

    // The rows are collected first, so a bad row can stop the conversion (ForeachRow cannot stop partway)
    TArray<TPair<FName, const FFudoMaterialRow*>> rows;
    table.ForeachRow<FFudoMaterialRow>(
        TEXT("ConvertMaterials"), [&rows](const FName& name, const FFudoMaterialRow& row) { rows.Emplace(name, &row); });

    // Every name is stored before any MaterialDef points to one, so adding names never moves a string that is pointed to
    out.Names.reserve(rows.Num());
    for (const TPair<FName, const FFudoMaterialRow*>& row : rows)
    {
        out.Names.emplace_back(TCHAR_TO_UTF8(*row.Key.ToString()));
    }

    bool hasEmptyMaterial = false;
    int32 index = 0;
    for (const TPair<FName, const FFudoMaterialRow*>& row : rows)
    {
        const FFudoMaterialRow& material = *row.Value;
        const TOptional<fudo::core::MaterialId> id = FudoConversion::ToFudoMaterialId(material.Id);
        if (!id.IsSet())
        {
            UE_LOG(
                LogFudo, Error, TEXT("The material %s has the ID %d, outside 0 to %d"), *row.Key.ToString(), material.Id, fudo::core::MaxMaterialId);
            return false;
        }
        const fudo::core::MaterialDef def{ *id, out.Names[index].c_str(), material.bIsSolid };
        ++index;

        if (def.Id != fudo::core::EmptyMaterialId)
        {
            out.Materials.push_back(def);
            continue;
        }
        if (hasEmptyMaterial)
        {
            UE_LOG(LogFudo, Error, TEXT("The material %s has the ID 0, which another row already has"), *row.Key.ToString());
            return false;
        }
        out.EmptyMaterial = def;
        hasEmptyMaterial = true;
    }
    if (!hasEmptyMaterial)
    {
        UE_LOG(LogFudo, Error, TEXT("The materials table %s needs a row with the ID 0 (the empty material)"), *table.GetPathName());
        return false;
    }
    return true;
}
} // namespace

void UFudoWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    CreateFudoWorld();
}

void UFudoWorldSubsystem::Deinitialize()
{
    OnStepped.Clear();
    FudoWorld.Reset();
    MaterialRowNames.Reset();
    MaterialsTable = nullptr;
    Super::Deinitialize();
}

void UFudoWorldSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    if (!FudoWorld.IsSet())
    {
        return;
    }

    PendingSeconds += DeltaTime;
    int32 stepCount = 0;
    for (; stepCount < MaxStepsPerFrame && PendingSeconds >= StepSeconds; ++stepCount)
    {
        FudoWorld->Step();
        PendingSeconds -= StepSeconds;
    }
    // Time that did not fit in this frame's steps is dropped, so a slow frame does not make the next ones slower too
    if (PendingSeconds >= StepSeconds)
    {
        PendingSeconds = 0.0f;
    }
    if (stepCount > 0)
    {
        OnStepped.Broadcast();
    }
}

TStatId UFudoWorldSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UFudoWorldSubsystem, STATGROUP_Tickables);
}

bool UFudoWorldSubsystem::EnqueueSetMaterial(const FIntVector& Cell, int32 MaterialId)
{
    if (!FudoWorld.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueSetMaterial: there is no Fudo world"));
        return false;
    }
    const TOptional<fudo::core::MaterialId> material = FudoConversion::ToFudoMaterialId(MaterialId);
    if (!material.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueSetMaterial: the material ID %d is outside 0 to %d"), MaterialId, fudo::core::MaxMaterialId);
        return false;
    }

    const fudo::terrain::SetMaterialCommand command{ FudoConversion::ToFudoCell(Cell), *material };
    if (const fudo::core::ValidationResult result = FudoWorld->EnqueueTerrainEdit(command); result.HasError())
    {
        LogFudoError(TEXT("EnqueueSetMaterial"), result.GetError());
        return false;
    }
    return true;
}

bool UFudoWorldSubsystem::EnqueueFillBox(const FIntVector& Min, const FIntVector& Max, int32 MaterialId)
{
    if (!FudoWorld.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueFillBox: there is no Fudo world"));
        return false;
    }
    const fudo::core::CellBox box{ FudoConversion::ToFudoCell(Min), FudoConversion::ToFudoCell(Max) };
    if (fudo::core::IsEmpty(box))
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueFillBox: Min %s is above Max %s on an axis"), *Min.ToString(), *Max.ToString());
        return false;
    }
    if (fudo::core::HasMoreCellsThan(box, MaxFillCells))
    {
        UE_LOG(LogFudo,
            Warning,
            TEXT("EnqueueFillBox: the box of %lld x %lld x %lld cells has more than %lld cells"),
            int64{ Max.X } - Min.X + 1,
            int64{ Max.Y } - Min.Y + 1,
            int64{ Max.Z } - Min.Z + 1,
            MaxFillCells);
        return false;
    }
    const TOptional<fudo::core::MaterialId> material = FudoConversion::ToFudoMaterialId(MaterialId);
    if (!material.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueFillBox: the material ID %d is outside 0 to %d"), MaterialId, fudo::core::MaxMaterialId);
        return false;
    }

    const fudo::terrain::FillBoxCommand command{ box, *material };
    if (const fudo::core::ValidationResult result = FudoWorld->EnqueueTerrainEdit(command); result.HasError())
    {
        LogFudoError(TEXT("EnqueueFillBox"), result.GetError());
        return false;
    }
    return true;
}

int32 UFudoWorldSubsystem::GetMaterial(const FIntVector& Cell) const
{
    if (!FudoWorld.IsSet())
    {
        return fudo::core::EmptyMaterialId;
    }
    return FudoWorld->GetTerrain()->GetMaterial(FudoConversion::ToFudoCell(Cell));
}

bool UFudoWorldSubsystem::LocationToCell(const FVector& Location, FIntVector& OutCell) const
{
    OutCell = FIntVector::ZeroValue;
    if (!FudoWorld.IsSet())
    {
        return false;
    }
    // The location comes from outside (e.g. Blueprint), so the checked conversion is used:
    // WorldToCell checks the range only with FUDO_ASSERT, which is compiled out of optimized builds
    const fudo::core::GridSpace& space = FudoWorld->GetTerrain()->GetSpace();
    const fudo::core::Result<fudo::core::CellCoord> cell = fudo::core::TryWorldToCell(space, FudoConversion::ToFudo(Location));
    if (cell.HasError())
    {
        return false;
    }
    OutCell = FudoConversion::FromFudoCell(*cell);
    return true;
}

FVector UFudoWorldSubsystem::CellToLocation(const FIntVector& Cell) const
{
    if (!FudoWorld.IsSet())
    {
        return FVector::ZeroVector;
    }
    const fudo::core::GridSpace& space = FudoWorld->GetTerrain()->GetSpace();
    const fudo::core::WorldPos corner = fudo::core::CellToWorld(space, FudoConversion::ToFudoCell(Cell));
    const double halfCell = space.CellSize / 2.0;
    return FudoConversion::FromFudo(corner + fudo::core::WorldPos{ halfCell, halfCell, halfCell });
}

bool UFudoWorldSubsystem::BoxToCells(const FBox& Box, FIntVector& OutMin, FIntVector& OutMax) const
{
    OutMin = FIntVector::ZeroValue;
    OutMax = FIntVector::ZeroValue;
    if (!FudoWorld.IsSet() || !Box.IsValid)
    {
        return false;
    }
    const fudo::core::GridSpace& space = FudoWorld->GetTerrain()->GetSpace();
    const fudo::core::Result<fudo::core::CellBox> cells =
        fudo::core::WorldBoxToCells(space, FudoConversion::ToFudo(Box.Min), FudoConversion::ToFudo(Box.Max));
    if (cells.HasError() || fudo::core::IsEmpty(*cells))
    {
        return false;
    }
    OutMin = FudoConversion::FromFudoCell(cells->Min);
    OutMax = FudoConversion::FromFudoCell(cells->Max);
    return true;
}

bool UFudoWorldSubsystem::TraceTerrain(const FVector& Start, const FVector& End, FIntVector& OutHitCell, FIntVector& OutCellBefore) const
{
    OutHitCell = FIntVector::ZeroValue;
    OutCellBefore = FIntVector::ZeroValue;
    if (!FudoWorld.IsSet())
    {
        return false;
    }
    const fudo::terrain::Terrain& terrain = *FudoWorld->GetTerrain();

    // The core only gives the cells on the segment. What counts as a hit is decided here
    TOptional<fudo::core::CellCoord> hit;
    TOptional<fudo::core::CellCoord> before;
    const fudo::core::ValidationResult result = fudo::core::ForEachCellOnSegment(
        terrain.GetSpace(), FudoConversion::ToFudo(Start), FudoConversion::ToFudo(End), [&terrain, &hit, &before](const fudo::core::CellCoord& cell) {
        if (terrain.GetMaterial(cell) != fudo::core::EmptyMaterialId)
        {
            hit = cell;
            return false;
        }
        before = cell;
        return true;
    });
    if (result.HasError() || !hit.IsSet())
    {
        return false;
    }
    OutHitCell = FudoConversion::FromFudoCell(*hit);
    OutCellBefore = FudoConversion::FromFudoCell(before.IsSet() ? *before : *hit);
    return true;
}

double UFudoWorldSubsystem::GetCellSize() const
{
    if (!FudoWorld.IsSet())
    {
        return 0.0;
    }
    return FudoConversion::FromFudoLength(FudoWorld->GetTerrain()->GetSpace().CellSize);
}

const FFudoMaterialRow* UFudoWorldSubsystem::FindMaterialRow(int32 MaterialId) const
{
    const FName* name = MaterialRowNames.Find(MaterialId);
    if (name == nullptr || MaterialsTable == nullptr)
    {
        return nullptr;
    }
    // A row removed or renamed during play is not found, which the callers treat like a material without a row
    return MaterialsTable->FindRow<FFudoMaterialRow>(*name, TEXT("FindMaterialRow"), false);
}

bool UFudoWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UFudoWorldSubsystem::CreateFudoWorld()
{
    const UFudoSettings* settings = GetDefault<UFudoSettings>();
    if (settings->StepsPerSecond <= 0 || settings->MaxStepsPerFrame <= 0)
    {
        UE_LOG(LogFudo, Error, TEXT("Set StepsPerSecond and MaxStepsPerFrame above 0 in Project Settings > Plugins > Fudo"));
        return;
    }

    if (settings->Materials.IsNull())
    {
        UE_LOG(LogFudo, Error, TEXT("Set the materials table in Project Settings > Plugins > Fudo"));
        return;
    }
    UDataTable* table = settings->Materials.LoadSynchronous();
    if (table == nullptr)
    {
        // The usual cause in a packaged build: the cook only follows references from assets, not from settings
        UE_LOG(LogFudo,
            Error,
            TEXT("Could not load the materials table %s. In a packaged build, add its folder to Project Settings > Packaging > "
                 "Additional Asset Directories to Cook"),
            *settings->Materials.ToString());
        return;
    }
    FConvertedMaterials materials;
    if (!ConvertMaterials(*table, materials))
    {
        return;
    }

    fudo::terrain::TerrainDesc terrain;
    terrain.Space.CellSize = settings->TerrainCellSize;
    terrain.Space.ChunkShift = settings->TerrainChunkShift;
    terrain.MaxTrackedChunks = settings->TerrainMaxTrackedChunks;

    fudo::world::WorldDesc desc;
    desc.EmptyMaterial = materials.EmptyMaterial;
    desc.Materials = materials.Materials.data();
    desc.MaterialCount = static_cast<int32>(materials.Materials.size());
    desc.Terrain = &terrain;

    fudo::core::Result<fudo::world::World> world = fudo::world::World::Create(desc);
    if (world.HasError())
    {
        LogFudoError(TEXT("Could not create the Fudo world"), world.GetError());
        return;
    }
    FudoWorld.Emplace(MoveTemp(world).GetValue());
    MaterialsTable = table;
    table->ForeachRow<FFudoMaterialRow>(
        TEXT("CreateFudoWorld"), [this](const FName& name, const FFudoMaterialRow& row) { MaterialRowNames.Add(row.Id, name); });
    StepSeconds = 1.0f / static_cast<float>(settings->StepsPerSecond);
    MaxStepsPerFrame = settings->MaxStepsPerFrame;
    PendingSeconds = 0.0f;
    UE_LOG(LogFudo,
        Log,
        TEXT("Created the Fudo world: %d materials, terrain cells of %g m, %d steps per second"),
        desc.MaterialCount + 1,
        terrain.Space.CellSize,
        settings->StepsPerSecond);
}
