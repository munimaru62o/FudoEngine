// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreMinimal.h"

class UFudoTerrainData;
class UWorld;
struct FFudoCaptureAreaDesc;

/**
 * The terrain baked for a level, if it can be used with the capture areas the level has now.
 * Logs why and returns null if there is a bake that cannot be used. A level without an AFudoBakedTerrain is not logged.
 */
const UFudoTerrainData* FindBakedTerrain(UWorld& level, TConstArrayView<FFudoCaptureAreaDesc> captureAreas);
