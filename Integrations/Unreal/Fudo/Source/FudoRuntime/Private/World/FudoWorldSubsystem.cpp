// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWorldSubsystem.h"

#include <algorithm>
#include <span>

#include "Bake/FudoBakedTerrainFinder.h"
#include "Bake/FudoTerrainData.h"
#include "Capture/FudoLevelCapture.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "Profiling/FudoProfiler.h"
#include "Settings/FudoMaterialRow.h"
#include "Settings/FudoSettings.h"
#include "Settings/FudoSettingsConversion.h"
#include "World/FudoTerrain.h"
#include "World/FudoWater.h"
#include "World/FudoWaterDescs.h"
#include "World/FudoWind.h"
#include "World/FudoWindDescs.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/water/Water.h"
#include "fudo/wind/Wind.h"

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
        Terrain->Disconnect();
        Terrain = nullptr;
    }
    if (Water != nullptr)
    {
        Water->Disconnect();
        Water = nullptr;
    }
    if (Wind != nullptr)
    {
        Wind->Disconnect();
        Wind = nullptr;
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
        if (Water != nullptr)
        {
            Water->Update();
        }
        if (Wind != nullptr)
        {
            Wind->Update();
        }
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
    // --- Settings ---
    const UFudoSettings& settings = *GetDefault<UFudoSettings>();
    if (settings.StepsPerSecond <= 0 || settings.MaxStepsPerFrame <= 0)
    {
        UE_LOG(LogFudo, Error, TEXT("Set StepsPerSecond and MaxStepsPerFrame above 0 in Project Settings > Plugins > Fudo"));
        return;
    }
    StepSeconds = 1.0f / static_cast<float>(settings.StepsPerSecond);
    MaxStepsPerFrame = settings.MaxStepsPerFrame;
    PendingSeconds = 0.0f;

    // --- Materials ---
    UDataTable* table = FudoSettingsConversion::LoadMaterialsTable(settings);
    FConvertedMaterials materials;
    if (table == nullptr || !FudoSettingsConversion::ConvertMaterials(*table, materials))
    {
        return;
    }
    MaterialsTable = table;
    table->ForeachRow<FFudoMaterialRow>(
        TEXT("CreateFudoWorld"), [this](const FName& name, const FFudoMaterialRow& row) { MaterialRowNames.Add(row.Id, name); });

    // --- Terrain ---
    const fudo::terrain::TerrainDesc terrainDesc = FudoSettingsConversion::MakeTerrainDesc(settings);
    const TArray<FFudoCaptureAreaDesc> captureAreas = FudoLevelCapture::FindAreas(*GetWorld());
    const UFudoTerrainData* bakedTerrain = FindBakedTerrain(*GetWorld(), captureAreas);

    // --- Water ---
    // The gravity of the level, which Chaos uses too, so things that the water moves (e.g. floating ones) and the water agree
    const double gravity = FudoConversion::ToFudoGravity(GetWorld()->GetGravityZ());
    const TOptional<FWaterDescs> waterDescs = MakeWaterDescs(settings, *GetWorld(), gravity);
    // Easy to miss in the table, and the water then lies out of sight inside the terrain
    UE_CLOG(waterDescs.IsSet() && std::ranges::none_of(materials.Materials, &fudo::core::MaterialDef::IsSolid),
        LogFudo,
        Warning,
        TEXT("No material in %s is solid (bIsSolid), so the water falls through the terrain to the bottom of its area"),
        *table->GetPathName());

    // --- Wind ---
    const TOptional<FWindDescs> windDescs = MakeWindDescs(settings, *GetWorld());

    // --- World ---
    fudo::world::WorldDesc worldDesc;
    worldDesc.EmptyMaterial = materials.EmptyMaterial;
    worldDesc.Materials = materials.Materials;
    worldDesc.Terrain = &terrainDesc;
    worldDesc.StepSeconds = 1.0 / settings.StepsPerSecond;
    worldDesc.Gravity = gravity;
    worldDesc.Profiler = FudoProfiler::Get();
    if (waterDescs.IsSet())
    {
        worldDesc.Water = &waterDescs->Water;
        worldDesc.WaterArea = waterDescs->Area;
    }
    if (windDescs.IsSet())
    {
        worldDesc.Wind = &windDescs->Wind;
        worldDesc.WindArea = windDescs->Area;
    }
    if (bakedTerrain != nullptr)
    {
        const TConstArrayView<uint8> bytes = bakedTerrain->GetBytes();
        worldDesc.TerrainData = std::as_bytes(std::span<const uint8>(bytes.GetData(), bytes.Num()));
    }
    fudo::core::Result<fudo::world::World> world = fudo::world::World::Create(worldDesc);
    if (world.HasError() && bakedTerrain != nullptr && world.GetError().Code == fudo::core::ErrorCode::InvalidData)
    {
        // E.g. the terrain settings or the materials table were changed since the bake
        const fudo::core::Error& error = world.GetError();
        UE_LOG(LogFudo,
            Warning,
            TEXT("Could not read the baked terrain %s (%s), so the level is captured. Bake again"),
            *bakedTerrain->GetPathName(),
            error.Message != nullptr ? UTF8_TO_TCHAR(error.Message) : TEXT(""));
        bakedTerrain = nullptr;
        worldDesc.TerrainData = {};
        world = fudo::world::World::Create(worldDesc);
    }
    if (world.HasError())
    {
        LogFudoError(TEXT("Could not create the Fudo world"), world.GetError());
        return;
    }
    FudoWorld.Emplace(MoveTemp(world).GetValue());

    Terrain = NewObject<UFudoTerrain>(this);
    Terrain->Connect(*FudoWorld);
    if (FudoWorld->GetWater() != nullptr)
    {
        Water = NewObject<UFudoWater>(this);
        Water->Connect(*FudoWorld, worldDesc.WaterArea);
    }
    if (FudoWorld->GetWind() != nullptr)
    {
        Wind = NewObject<UFudoWind>(this);
        Wind->Connect(*FudoWorld);
    }

    UE_LOG(LogFudo,
        Log,
        TEXT("Created the Fudo world: %d materials, terrain cells of %g m, %d water chunks, %d wind chunks, %d steps per second"),
        static_cast<int32>(materials.Materials.size()) + 1,
        terrainDesc.Space.CellSize,
        FudoWorld->GetWater() != nullptr ? FudoWorld->GetWater()->GetChunkCount() : 0,
        FudoWorld->GetWind() != nullptr ? FudoWorld->GetWind()->GetChunkCount() : 0,
        settings.StepsPerSecond);

    if (bakedTerrain != nullptr)
    {
        UE_LOG(LogFudo, Log, TEXT("Read the baked terrain %s (%d bytes)"), *bakedTerrain->GetPathName(), bakedTerrain->GetBytes().Num());
    }
    else
    {
        FudoLevelCapture::Capture(*GetWorld(), captureAreas, *FudoWorld);
    }
}
