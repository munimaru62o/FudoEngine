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
#include "FudoTerrain.h"

#include "fudo/core/Material.h"
#include "fudo/core/Result.h"
#include "fudo/terrain/Terrain.h"

namespace
{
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
    if (Terrain != nullptr)
    {
        // A Blueprint may still keep the terrain
        Terrain->FudoWorld = nullptr;
        Terrain = nullptr;
    }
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

    if (settings->MaterialsTable.IsNull())
    {
        UE_LOG(LogFudo, Error, TEXT("Set the materials table in Project Settings > Plugins > Fudo"));
        return;
    }
    UDataTable* table = settings->MaterialsTable.LoadSynchronous();
    if (table == nullptr)
    {
        // The usual cause in a packaged build: the cook only follows references from assets, not from settings
        UE_LOG(LogFudo,
            Error,
            TEXT("Could not load the materials table %s. In a packaged build, add its folder to Project Settings > Packaging > "
                 "Additional Asset Directories to Cook"),
            *settings->MaterialsTable.ToString());
        return;
    }
    FConvertedMaterials materials;
    if (!ConvertMaterials(*table, materials))
    {
        return;
    }

    fudo::terrain::TerrainDesc terrainDesc;
    terrainDesc.Space.CellSize = settings->TerrainCellSize;
    terrainDesc.Space.ChunkShift = settings->TerrainChunkShift;
    terrainDesc.MaxTrackedChunks = settings->TerrainMaxTrackedChunks;

    fudo::world::WorldDesc desc;
    desc.EmptyMaterial = materials.EmptyMaterial;
    desc.Materials = materials.Materials;
    desc.Terrain = &terrainDesc;

    fudo::core::Result<fudo::world::World> world = fudo::world::World::Create(desc);
    if (world.HasError())
    {
        LogFudoError(TEXT("Could not create the Fudo world"), world.GetError());
        return;
    }
    FudoWorld.Emplace(MoveTemp(world).GetValue());
    Terrain = NewObject<UFudoTerrain>(this);
    Terrain->FudoWorld = FudoWorld.GetPtrOrNull();
    MaterialsTable = table;
    table->ForeachRow<FFudoMaterialRow>(
        TEXT("CreateFudoWorld"), [this](const FName& name, const FFudoMaterialRow& row) { MaterialRowNames.Add(row.Id, name); });
    StepSeconds = 1.0f / static_cast<float>(settings->StepsPerSecond);
    MaxStepsPerFrame = settings->MaxStepsPerFrame;
    PendingSeconds = 0.0f;
    UE_LOG(LogFudo,
        Log,
        TEXT("Created the Fudo world: %d materials, terrain cells of %g m, %d steps per second"),
        static_cast<int32>(desc.Materials.size()) + 1,
        terrainDesc.Space.CellSize,
        settings->StepsPerSecond);
}
