// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoTerrain.h"

#include <optional>

#include "FudoConversion.h"
#include "FudoLog.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/terrain/Terrain.h"

namespace
{
/**
 * @struct FMaterialFill
 * @brief The material and the fill of an edit, in the types of the core.
 */
struct FMaterialFill
{
    fudo::core::MaterialId Material;
    uint8_t Fill;
};

/**
 * The material and the fill that Blueprint gave to an edit, or unset with a warning in the log if one is outside its range.
 *
 * @param functionName The function that was called, for the warning.
 */
TOptional<FMaterialFill> ToMaterialFill(const TCHAR* functionName, int32 materialId, float fill)
{
    const TOptional<fudo::core::MaterialId> fudoMaterial = FudoConversion::ToFudoMaterialId(materialId);
    if (!fudoMaterial.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the material ID %d is outside 0 to %d"), functionName, materialId, fudo::core::MaxMaterialId);
        return {};
    }
    const TOptional<uint8_t> fudoFill = FudoConversion::ToFudoFill(fill);
    if (!fudoFill.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the fill %g is outside 0 to 1"), functionName, fill);
        return {};
    }
    return FMaterialFill{ *fudoMaterial, *fudoFill };
}
} // namespace

bool UFudoTerrain::EnqueueSetMaterial(const FIntVector& Cell, int32 MaterialId, float Fill)
{
    const TOptional<FMaterialFill> materialFill = ToMaterialFill(TEXT("EnqueueSetMaterial"), MaterialId, Fill);
    if (!materialFill.IsSet())
    {
        return false;
    }
    return Enqueue(TEXT("EnqueueSetMaterial"),
        fudo::terrain::SetMaterialCommand{ FudoConversion::ToFudoCell(Cell), materialFill->Material, materialFill->Fill });
}

bool UFudoTerrain::EnqueueFillBox(const FIntVector& Min, const FIntVector& Max, int32 MaterialId, float Fill)
{
    const fudo::core::CellBox box{ FudoConversion::ToFudoCell(Min), FudoConversion::ToFudoCell(Max) };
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
    const TOptional<FMaterialFill> materialFill = ToMaterialFill(TEXT("EnqueueFillBox"), MaterialId, Fill);
    if (!materialFill.IsSet())
    {
        return false;
    }
    return Enqueue(TEXT("EnqueueFillBox"), fudo::terrain::FillBoxCommand{ box, materialFill->Material, materialFill->Fill });
}

int32 UFudoTerrain::GetMaterialId(const FIntVector& Cell) const
{
    return FudoWorld != nullptr ? FudoWorld->GetTerrain()->GetMaterial(FudoConversion::ToFudoCell(Cell)) : EmptyMaterialId;
}

bool UFudoTerrain::FindGround(const FVector& Location, double& OutHeight, int32& OutMaterialId) const
{
    OutHeight = 0.0;
    OutMaterialId = EmptyMaterialId;
    if (FudoWorld == nullptr)
    {
        return false;
    }
    const fudo::terrain::Terrain& terrain = *FudoWorld->GetTerrain();
    // At height 0, so any height of the location is fine
    const fudo::core::WorldPos pos = FudoConversion::ToFudo(FVector(Location.X, Location.Y, 0.0));
    const fudo::core::Result<fudo::core::CellCoord> cell = fudo::core::TryWorldToCell(terrain.GetSpace(), pos);
    if (cell.HasError())
    {
        return false;
    }
    const std::optional<fudo::terrain::TerrainGround> ground =
        terrain.FindGround(fudo::core::ColumnCoord{ cell->X, cell->Y }, FudoWorld->GetMaterials());
    if (!ground.has_value())
    {
        return false;
    }
    OutHeight = FudoConversion::FromFudoLength(ground->Height);
    OutMaterialId = ground->Material;
    return true;
}

FFudoGridSpace UFudoTerrain::GetSpace() const
{
    return FudoWorld != nullptr ? FFudoGridSpace(FudoWorld->GetTerrain()->GetSpace()) : FFudoGridSpace();
}

bool UFudoTerrain::Trace(const FVector& Start, const FVector& End, FIntVector& OutHitCell, FIntVector& OutCellBefore) const
{
    OutHitCell = FIntVector::ZeroValue;
    OutCellBefore = FIntVector::ZeroValue;
    if (FudoWorld == nullptr)
    {
        return false;
    }
    const std::optional<fudo::terrain::TerrainHit> hit = FudoWorld->GetTerrain()->Trace(FudoConversion::ToFudo(Start), FudoConversion::ToFudo(End));
    if (!hit.has_value())
    {
        return false;
    }
    OutHitCell = FudoConversion::FromFudoCell(hit->Cell);
    OutCellBefore = FudoConversion::FromFudoCell(hit->CellBefore);
    return true;
}

void UFudoTerrain::Connect(fudo::world::World& world)
{
    check(world.GetTerrain() != nullptr);
    FudoWorld = &world;
}

void UFudoTerrain::Disconnect()
{
    FudoWorld = nullptr;
}

bool UFudoTerrain::Enqueue(const TCHAR* functionName, const fudo::terrain::EditCommand& command)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the Fudo world of this terrain has ended"), functionName);
        return false;
    }
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        LogFudoError(functionName, result.GetError());
        return false;
    }
    return true;
}
