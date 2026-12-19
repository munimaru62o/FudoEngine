// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWorldSubsystem.h"

#include <algorithm>
#include <span>

#include "Areas/FudoWaterArea.h"
#include "Areas/FudoWindArea.h"
#include "Bake/FudoBakedTerrain.h"
#include "Bake/FudoTerrainData.h"
#include "Capture/FudoLevelCapture.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FudoLog.h"
#include "Grid/FudoConversion.h"
#include "Profiling/FudoProfiler.h"
#include "Settings/FudoMaterialRow.h"
#include "Settings/FudoSettings.h"
#include "Settings/FudoSettingsConversion.h"
#include "World/FudoTerrain.h"
#include "World/FudoWater.h"
#include "World/FudoWind.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/terrain/Terrain.h"

namespace
{
/**
 * The most columns the area of the water may have (2^22, or 1 km x 1 km with columns of 0.5 m).
 * Every column takes memory and is calculated at each step, so a box scaled by mistake could otherwise stall the game.
 */
constexpr int64 MaxWaterColumns = int64{ 1 } << 22;

/**
 * The chunks and the floor of the water area placed in a level. Logs why and returns false if the area cannot be used.
 *
 * @param waterSpace Must have passed fudo::core::Validate().
 */
bool ConvertWaterArea(const AFudoWaterArea& area, const fudo::core::ColumnSpace& waterSpace, fudo::world::WaterAreaDesc& out)
{
    const FBox box = area.GetBox();
    const fudo::core::Result<fudo::core::ColumnChunkBox> chunks =
        fudo::core::WorldBoxToChunks(waterSpace, FudoConversion::ToFudo(box.Min), FudoConversion::ToFudo(box.Max));
    if (chunks.HasError())
    {
        LogFudoError(*area.GetName(), chunks.GetError());
        return false;
    }

    const int64 chunkCountX = int64{ chunks->Max.X } - chunks->Min.X + 1;
    const int64 chunkCountY = int64{ chunks->Max.Y } - chunks->Min.Y + 1;
    const int64 maxChunkCount = MaxWaterColumns / fudo::core::GetCellsPerChunk(waterSpace);
    // Divided instead of multiplied, so a huge area does not overflow
    if (chunkCountX > maxChunkCount / chunkCountY)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("%s: the area of %lld x %lld water chunks has more than %lld columns, so the level has no water"),
            *area.GetName(),
            chunkCountX,
            chunkCountY,
            MaxWaterColumns);
        return false;
    }
    out.MinChunk = chunks->Min;
    out.MaxChunk = chunks->Max;
    out.FloorHeight = static_cast<float>(FudoConversion::ToFudoLength(box.Min.Z));
    return true;
}

/** The water of a level, for fudo::world::WorldDesc. */
struct FWaterDescs
{
    fudo::sim::WaterDesc Water;
    fudo::world::WaterAreaDesc Area;
};

/**
 * Makes the descs of the water from the project settings and the water area placed in the level.
 * Returns nothing if the level has no water area, or if they cannot be used (logged as an error):
 * the world is then made without water, so the terrain and the wind still work.
 *
 * @param gravity The gravity of the Fudo world (m/s^2), which the water is checked with.
 */
TOptional<FWaterDescs> MakeWaterDescs(const UFudoSettings& settings, UWorld* level, double gravity)
{
    const AFudoWaterArea* area = nullptr;
    for (TActorIterator<AFudoWaterArea> it(level); it; ++it)
    {
        if (area != nullptr)
        {
            UE_LOG(LogFudo, Error, TEXT("The level has more than one water area (%s and %s), so it has no water"), *area->GetName(), *it->GetName());
            return {};
        }
        area = *it;
    }
    if (area == nullptr)
    {
        return {};
    }

    // Checked here for a clearer message than the one of the water settings below
    if (gravity <= 0.0)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("The gravity of the level (%f cm/s^2 along Z, from World Settings or Project Settings > Physics) has to pull down for the water to "
                 "flow, so the level has no water"),
            level->GetGravityZ());
        return {};
    }

    FWaterDescs descs;
    descs.Water.Space.CellSize = settings.WaterCellSize;
    descs.Water.Space.ChunkShift = settings.WaterChunkShift;
    descs.Water.StepSeconds = 1.0 / settings.StepsPerSecond;
    descs.Water.PipeDepth = settings.WaterPipeDepth;
    descs.Water.FlowDamping = settings.WaterFlowDamping;
    // World::Create checks this too, but the area can only be converted with a valid size of the columns
    if (const fudo::core::ValidationResult valid = fudo::sim::Validate(descs.Water, gravity); valid.HasError())
    {
        LogFudoError(TEXT("The water settings in Project Settings > Plugins > Fudo are not valid, so the level has no water"), valid.GetError());
        return {};
    }
    if (!ConvertWaterArea(*area, descs.Water.Space, descs.Area))
    {
        return {};
    }
    return descs;
}

/**
 * The most cells the area of the wind may have (2^18, e.g. 64 x 64 x 64, or 256 m x 256 m x 256 m with cells of 4 m).
 * Lower than for the water, since each cell is calculated many times per step to keep the air even.
 */
constexpr int64 MaxWindCells = int64{ 1 } << 18;

/**
 * The chunks of the wind area placed in a level. Logs why and returns false if the area cannot be used.
 *
 * @param windSpace Must have passed fudo::core::Validate().
 */
bool ConvertWindArea(const AFudoWindArea& area, const fudo::core::GridSpace& windSpace, fudo::world::WindAreaDesc& out)
{
    const FBox box = area.GetBox();
    const fudo::core::Result<fudo::core::CellBox> cells =
        fudo::core::WorldBoxToCells(windSpace, FudoConversion::ToFudo(box.Min), FudoConversion::ToFudo(box.Max));
    if (cells.HasError())
    {
        LogFudoError(*area.GetName(), cells.GetError());
        return false;
    }
    if (fudo::core::IsEmpty(*cells))
    {
        UE_LOG(LogFudo, Error, TEXT("%s: the box is thinner than a wind cell on some axis, so it has no wind"), *area.GetName());
        return false;
    }

    const fudo::core::ChunkCoord minChunk = fudo::core::CellToChunk(windSpace, cells->Min);
    const fudo::core::ChunkCoord maxChunk = fudo::core::CellToChunk(windSpace, cells->Max);
    const int64 chunkCountX = int64{ maxChunk.X } - minChunk.X + 1;
    const int64 chunkCountY = int64{ maxChunk.Y } - minChunk.Y + 1;
    const int64 chunkCountZ = int64{ maxChunk.Z } - minChunk.Z + 1;
    const int64 maxChunkCount = MaxWindCells / fudo::core::GetCellsPerChunk(windSpace);
    // Divided instead of multiplied, so a huge area does not overflow
    if (maxChunkCount == 0 || chunkCountX > maxChunkCount / chunkCountY / chunkCountZ)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("%s: the area of %lld x %lld x %lld wind chunks has more than %lld cells, so the level has no wind"),
            *area.GetName(),
            chunkCountX,
            chunkCountY,
            chunkCountZ,
            MaxWindCells);
        return false;
    }
    out.MinChunk = minChunk;
    out.MaxChunk = maxChunk;
    return true;
}

/** The wind of a level, for fudo::world::WorldDesc. */
struct FWindDescs
{
    fudo::sim::WindDesc Wind;
    fudo::world::WindAreaDesc Area;
};

/**
 * Makes the descs of the wind from the project settings and the wind area placed in the level.
 * Returns nothing if the level has no wind area, or if they cannot be used (logged as an error):
 * the world is then made without wind, so the terrain and the water still work.
 */
TOptional<FWindDescs> MakeWindDescs(const UFudoSettings& settings, UWorld* level)
{
    const AFudoWindArea* area = nullptr;
    for (TActorIterator<AFudoWindArea> it(level); it; ++it)
    {
        if (area != nullptr)
        {
            UE_LOG(LogFudo, Error, TEXT("The level has more than one wind area (%s and %s), so it has no wind"), *area->GetName(), *it->GetName());
            return {};
        }
        area = *it;
    }
    if (area == nullptr)
    {
        return {};
    }

    FWindDescs descs;
    descs.Wind.Space.CellSize = settings.WindCellSize;
    descs.Wind.Space.ChunkShift = settings.WindChunkShift;
    // A whole number of steps of the world, which the world requires. Rounded in double, so a huge value does not overflow
    const double windStepInterval = FMath::Max(1.0, FMath::RoundToDouble(settings.WindStepSeconds * settings.StepsPerSecond));
    if (!(windStepInterval <= fudo::world::MaxWindStepInterval))
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("WindStepSeconds (%g s) in Project Settings > Plugins > Fudo is longer than %d steps, so the level has no wind"),
            settings.WindStepSeconds,
            fudo::world::MaxWindStepInterval);
        return {};
    }
    descs.Wind.StepSeconds = windStepInterval / settings.StepsPerSecond;
    descs.Wind.PressureIterations = settings.WindPressureIterations;
    const FVector ambientWind = area->GetAmbientWind();
    descs.Wind.AmbientWind = fudo::sim::WindVelocity{
        static_cast<float>(FudoConversion::ToFudoLength(ambientWind.X)),
        static_cast<float>(FudoConversion::ToFudoLength(ambientWind.Y)),
        static_cast<float>(FudoConversion::ToFudoLength(ambientWind.Z)),
    };
    // World::Create checks this too, but the area can only be converted with a valid size of the cells
    if (const fudo::core::ValidationResult valid = fudo::sim::Validate(descs.Wind); valid.HasError())
    {
        LogFudoError(TEXT("The wind settings in Project Settings > Plugins > Fudo, or the ambient wind of the wind area, are not valid, so the level "
                          "has no wind"),
            valid.GetError());
        return {};
    }
    if (!ConvertWindArea(*area, descs.Wind.Space, descs.Area))
    {
        return {};
    }
    return descs;
}

/**
 * The terrain baked for a level, if it can be used with the capture areas the level has now.
 * Logs why and returns null if there is a bake that cannot be used. A level without an AFudoBakedTerrain is not logged.
 */
const UFudoTerrainData* FindBakedTerrain(UWorld* level, TConstArrayView<FFudoCaptureAreaDesc> captureAreas)
{
    const AFudoBakedTerrain* bakedTerrain = nullptr;
    for (TActorIterator<AFudoBakedTerrain> it(level); it; ++it)
    {
        if (bakedTerrain != nullptr)
        {
            UE_LOG(LogFudo,
                Error,
                TEXT("The level has more than one baked terrain (%s and %s), so neither is used"),
                *bakedTerrain->GetName(),
                *it->GetName());
            return nullptr;
        }
        bakedTerrain = *it;
    }
    if (bakedTerrain == nullptr)
    {
        return nullptr;
    }

    const UFudoTerrainData* data = bakedTerrain->GetData();
    if (data == nullptr || data->GetBytes().IsEmpty())
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the terrain was not baked yet, so the level is captured"), *bakedTerrain->GetName());
        return nullptr;
    }
    if (!data->HasSameCaptureAreas(captureAreas))
    {
        UE_LOG(LogFudo,
            Warning,
            TEXT("%s: the capture areas were changed since the bake, so the level is captured. Bake again"),
            *bakedTerrain->GetName());
        return nullptr;
    }
    return data;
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
    const UFudoTerrainData* bakedTerrain = FindBakedTerrain(GetWorld(), captureAreas);

    // --- Water ---
    // The gravity of the level, which Chaos uses too, so things that the water moves (e.g. floating ones) and the water agree
    const double gravity = FudoConversion::ToFudoGravity(GetWorld()->GetGravityZ());
    const TOptional<FWaterDescs> waterDescs = MakeWaterDescs(settings, GetWorld(), gravity);
    // Easy to miss in the table, and the water then lies out of sight inside the terrain
    UE_CLOG(waterDescs.IsSet() && std::ranges::none_of(materials.Materials, &fudo::core::MaterialDef::IsSolid),
        LogFudo,
        Warning,
        TEXT("No material in %s is solid (bIsSolid), so the water falls through the terrain to the bottom of its area"),
        *table->GetPathName());

    // --- Wind ---
    const TOptional<FWindDescs> windDescs = MakeWindDescs(settings, GetWorld());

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
        Water->Connect(*FudoWorld);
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
