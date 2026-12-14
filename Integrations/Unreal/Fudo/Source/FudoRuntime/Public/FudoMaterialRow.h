// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"

#include "FudoMaterialRow.generated.h"

/**
 * @struct FFudoMaterialRow
 * @brief One material in the materials DataTable, registered with the core when the world is created.
 *
 * The row name is the material's name. Id is the persistent ID that the core stores in its cells,
 * so it must not change once cells are saved with it.
 * The row with Id 0 is the empty material (e.g. air), which every cell has until something is placed in it.
 * Anything only the game uses (e.g. how a material looks or sounds) is added here and looked up by Id,
 * and is not given to the core.
 */
USTRUCT(BlueprintType)
struct FUDORUNTIME_API FFudoMaterialRow : public FTableRowBase
{
    GENERATED_BODY()

    /** The persistent ID, unique in the table. Give IDs from 1 up without gaps, since the core's table grows to the largest ID. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fudo", meta = (ClampMin = "0", ClampMax = "65535"))
    int32 Id = 0;

    /** Whether the material blocks things, e.g. stone (true) or air (false). */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fudo")
    bool bIsSolid = false;

    /** The color the cells are drawn with. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fudo")
    FLinearColor Color = FLinearColor::White;
};
