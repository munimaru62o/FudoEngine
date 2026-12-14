// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoWorldSubsystem.h"

#include <limits>
#include <string>
#include <vector>

#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "FudoMaterialRow.h"
#include "FudoSettings.h"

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

    const TMap<FName, uint8*>& rows = table.GetRowMap();
    // Every name is stored before any MaterialDef points to one, so adding names never moves a string that is pointed to
    out.Names.reserve(rows.Num());
    for (const TPair<FName, uint8*>& row : rows)
    {
        out.Names.emplace_back(TCHAR_TO_UTF8(*row.Key.ToString()));
    }

    bool hasEmptyMaterial = false;
    int32 index = 0;
    for (const TPair<FName, uint8*>& row : rows)
    {
        const FFudoMaterialRow& material = *reinterpret_cast<const FFudoMaterialRow*>(row.Value);
        if (material.Id < 0 || material.Id > std::numeric_limits<fudo::core::MaterialId>::max())
        {
            UE_LOG(LogFudo, Error, TEXT("The material %s has the ID %d, outside 0 to 65535"), *row.Key.ToString(), material.Id);
            return false;
        }
        const fudo::core::MaterialDef def{ static_cast<fudo::core::MaterialId>(material.Id), out.Names[index].c_str(), material.bIsSolid };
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
    FudoWorld.Reset();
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
    for (int32 step = 0; step < MaxStepsPerFrame && PendingSeconds >= StepSeconds; ++step)
    {
        FudoWorld->Step();
        PendingSeconds -= StepSeconds;
    }
    // Time that did not fit in this frame's steps is dropped, so a slow frame does not make the next ones slower too
    if (PendingSeconds >= StepSeconds)
    {
        PendingSeconds = 0.0;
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
    if (MaterialId < 0 || MaterialId > std::numeric_limits<fudo::core::MaterialId>::max())
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueSetMaterial: the material ID %d is outside 0 to 65535"), MaterialId);
        return false;
    }

    const fudo::terrain::SetMaterialCommand command{ FudoConversion::ToFudoCell(Cell), static_cast<fudo::core::MaterialId>(MaterialId) };
    if (const fudo::core::ValidationResult result = FudoWorld->EnqueueTerrainEdit(command); result.HasError())
    {
        LogFudoError(TEXT("EnqueueSetMaterial"), result.GetError());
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

FIntVector UFudoWorldSubsystem::LocationToCell(const FVector& Location) const
{
    if (!FudoWorld.IsSet())
    {
        return FIntVector::ZeroValue;
    }
    const fudo::core::GridSpace& space = FudoWorld->GetTerrain()->GetSpace();
    return FudoConversion::FromFudoCell(fudo::core::WorldToCell(space, FudoConversion::ToFudo(Location)));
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

double UFudoWorldSubsystem::GetCellSize() const
{
    if (!FudoWorld.IsSet())
    {
        return 0.0;
    }
    return FudoConversion::FromFudoLength(FudoWorld->GetTerrain()->GetSpace().CellSize);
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
    const UDataTable* table = settings->Materials.LoadSynchronous();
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
    StepSeconds = 1.0 / settings->StepsPerSecond;
    MaxStepsPerFrame = settings->MaxStepsPerFrame;
    PendingSeconds = 0.0;
    UE_LOG(LogFudo,
        Log,
        TEXT("Created the Fudo world: %d materials, terrain cells of %g m, %d steps per second"),
        desc.MaterialCount + 1,
        terrain.Space.CellSize,
        settings->StepsPerSecond);
}
