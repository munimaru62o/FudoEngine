// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Bake/FudoTerrainData.h"

#include <span>

#include "Capture/FudoLevelCapture.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "HAL/PlatformTime.h"
#include "Settings/FudoSettings.h"
#include "Settings/FudoSettingsConversion.h"

#include "fudo/core/base/Result.h"
#include "fudo/terrain/Serialization.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

namespace
{
/** Whether two capture areas capture the same, wherever they are in the level and whatever their names. */
bool IsSameCapture(const FFudoCaptureAreaDesc& a, const FFudoCaptureAreaDesc& b)
{
    // Compared exactly: an area that was not changed has the same box, since it comes from the transform saved in the level
    return a.Box == b.Box && a.MaterialId == b.MaterialId;
}
} // namespace

void UFudoTerrainData::Serialize(FArchive& Ar)
{
    Super::Serialize(Ar);
    Ar << Bytes;
}

bool UFudoTerrainData::HasSameCaptureAreas(TConstArrayView<FFudoCaptureAreaDesc> areas) const
{
    if (areas.Num() != CaptureAreas.Num())
    {
        return false;
    }
    // Each baked area is matched with one area of the level, so two equal areas are not matched with the same one
    TArray<bool> isMatched;
    isMatched.SetNumZeroed(CaptureAreas.Num());
    for (const FFudoCaptureAreaDesc& area : areas)
    {
        bool hasMatch = false;
        for (int32 index = 0; index < CaptureAreas.Num(); ++index)
        {
            if (!isMatched[index] && IsSameCapture(area, CaptureAreas[index]))
            {
                isMatched[index] = true;
                hasMatch = true;
                break;
            }
        }
        if (!hasMatch)
        {
            return false;
        }
    }
    return true;
}

#if WITH_EDITOR
bool UFudoTerrainData::Bake(const UWorld& level)
{
    const double startSeconds = FPlatformTime::Seconds();

    // --- Materials ---
    const UFudoSettings& settings = *GetDefault<UFudoSettings>();
    const UDataTable* table = FudoSettingsConversion::LoadMaterialsTable(settings);
    FConvertedMaterials materials;
    if (table == nullptr || !FudoSettingsConversion::ConvertMaterials(*table, materials))
    {
        return false;
    }

    // --- World ---
    const fudo::terrain::TerrainDesc terrainDesc = FudoSettingsConversion::MakeTerrainDesc(settings);
    fudo::world::WorldDesc worldDesc;
    worldDesc.EmptyMaterial = materials.EmptyMaterial;
    worldDesc.Materials = materials.Materials;
    worldDesc.Terrain = &terrainDesc;
    fudo::core::Result<fudo::world::World> world = fudo::world::World::Create(worldDesc);
    if (world.HasError())
    {
        LogFudoError(TEXT("Could not create the Fudo world to bake the terrain"), world.GetError());
        return false;
    }

    // --- Capture ---
    TArray<FFudoCaptureAreaDesc> areas = FudoLevelCapture::FindAreas(level);
    // A bake without an area would be used as if it were complete, even after the area is fixed:
    // fixing e.g. the materials table does not change the areas that the bake is compared with
    if (const int32 skippedCount = FudoLevelCapture::Capture(level, areas, *world); skippedCount > 0)
    {
        UE_LOG(LogFudo, Error, TEXT("Did not bake the terrain: %d of %d capture areas could not be captured"), skippedCount, areas.Num());
        return false;
    }
    // Applies the edits that were queued
    world->Step();

    // --- Bytes ---
    const fudo::terrain::Terrain& terrain = *world->GetTerrain();
    const std::size_t size = fudo::terrain::GetSerializedSize(terrain);
    if (size > static_cast<std::size_t>(TNumericLimits<int32>::Max()))
    {
        UE_LOG(LogFudo, Error, TEXT("The baked terrain takes %llu bytes, more than an asset can keep"), static_cast<uint64>(size));
        return false;
    }
    TArray<uint8> bytes;
    bytes.SetNumUninitialized(static_cast<int32>(size));
    fudo::terrain::Serialize(terrain, std::as_writable_bytes(FudoConversion::ToFudoSpan(MakeArrayView(bytes))));

    Bytes = MoveTemp(bytes);
    CaptureAreas = MoveTemp(areas);
    BakeTime = FDateTime::UtcNow();
    UE_LOG(LogFudo,
        Log,
        TEXT("Baked the terrain of %s: %d capture areas, %d bytes in %.1f ms"),
        *level.GetName(),
        CaptureAreas.Num(),
        Bytes.Num(),
        (FPlatformTime::Seconds() - startSeconds) * 1000.0);
    return true;
}
#endif
