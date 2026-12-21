// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoTerrain.h"

#include <optional>

#include "FudoLog.h"
#include "Grid/FudoConversion.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/terrain/Terrain.h"

bool UFudoTerrain::EnqueueSetMaterial(const FIntVector& Cell, int32 MaterialId, float Fill)
{
    const TOptional<fudo::core::MaterialId> material = FudoConversion::ToFudoMaterialId(MaterialId);
    if (!material.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueSetMaterial: the material ID %d is outside 0 to %d"), MaterialId, fudo::core::MaxMaterialId);
        return false;
    }
    const TOptional<uint8_t> fill = FudoConversion::ToFudoFill(Fill);
    if (!fill.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueSetMaterial: the fill %g is outside 0 to 1"), Fill);
        return false;
    }
    return Enqueue(TEXT("EnqueueSetMaterial"), fudo::terrain::SetMaterialCommand{ FudoConversion::ToFudoCell(Cell), *material, *fill });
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
    const TOptional<fudo::core::MaterialId> material = FudoConversion::ToFudoMaterialId(MaterialId);
    if (!material.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueFillBox: the material ID %d is outside 0 to %d"), MaterialId, fudo::core::MaxMaterialId);
        return false;
    }
    const TOptional<uint8_t> fill = FudoConversion::ToFudoFill(Fill);
    if (!fill.IsSet())
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueFillBox: the fill %g is outside 0 to 1"), Fill);
        return false;
    }
    return Enqueue(TEXT("EnqueueFillBox"), fudo::terrain::FillBoxCommand{ box, *material, *fill });
}

int32 UFudoTerrain::GetMaterialId(const FIntVector& Cell) const
{
    return FudoWorld != nullptr ? FudoWorld->GetTerrain()->GetMaterial(FudoConversion::ToFudoCell(Cell)) : EmptyMaterialId;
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
