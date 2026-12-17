// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"

#include "FudoBakedTerrain.generated.h"

class UFudoTerrainData;

/**
 * @class AFudoBakedTerrain
 * @brief Gives the Fudo world of a level the terrain baked in the editor, so it does not capture the level when the game begins play.
 *
 * Place one in a level with AFudoCaptureAreas, then press Bake in its details.
 * The terrain is stored in an asset next to the level (<level>_FudoTerrain), and the level saves the reference to it.
 * Save both after baking.
 *
 * The level is captured as if there were no bake (and a warning is logged) if
 * - the capture areas were moved, added, removed or given another material since the bake
 * - the terrain settings or the materials table were changed so that the bake cannot be read
 *
 * @note Moving or changing what is in the capture areas (e.g. a mesh) is not noticed. Bake again after that.
 * @note In a level with World Partition, only what is loaded is baked.
 */
UCLASS()
class FUDORUNTIME_API AFudoBakedTerrain : public AInfo
{
    GENERATED_BODY()

  public:
    /** The baked terrain, or null if it was not baked yet. */
    UFudoTerrainData* GetData() const { return Data; }

#if WITH_EDITOR
    /** For the Bake button. Call Modify first, so it can be undone. */
    void SetData(UFudoTerrainData* InData) { Data = InData; }
#endif

  private:
    /** The baked terrain. Set by the Bake button, which also creates the asset. */
    UPROPERTY(EditAnywhere, Category = "Fudo")
    TObjectPtr<UFudoTerrainData> Data;
};
