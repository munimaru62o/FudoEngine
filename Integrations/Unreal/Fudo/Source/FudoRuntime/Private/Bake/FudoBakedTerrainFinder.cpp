// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Bake/FudoBakedTerrainFinder.h"

#include "Bake/FudoBakedTerrain.h"
#include "Bake/FudoTerrainData.h"
#include "FudoLog.h"
#include "World/FudoLevelActors.h"

const UFudoTerrainData* FindBakedTerrain(UWorld& level, TConstArrayView<FFudoCaptureAreaDesc> captureAreas)
{
    const AFudoBakedTerrain* bakedTerrain = FindOnlyActor<AFudoBakedTerrain>(level);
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
