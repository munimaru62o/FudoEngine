// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoWater.h"

#include "FudoConversion.h"
#include "FudoLog.h"

#include "fudo/core/ColumnSpace.h"
#include "fudo/core/Result.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/water/WaterCommand.h"

bool UFudoWater::EnqueueAdd(const FVector& Location, float CubicMeters)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueAdd: the Fudo world of this water has ended"));
        return false;
    }
    const fudo::sim::AddWaterCommand command{ FudoConversion::ToFudo(Location), CubicMeters };
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        LogFudoError(TEXT("EnqueueAdd"), result.GetError());
        return false;
    }
    return true;
}

bool UFudoWater::IsInArea(const FVector& Location) const
{
    if (FudoWorld == nullptr)
    {
        return false;
    }
    const fudo::sim::Water& water = *FudoWorld->GetWater();
    const fudo::core::Result<fudo::core::ColumnCoord> column = fudo::core::TryWorldToCell(water.GetSpace(), FudoConversion::ToFudo(Location));
    return column.HasValue() && water.TryGetGroundHeight(*column) != nullptr;
}

double UFudoWater::GetDepth(const FVector& Location) const
{
    if (FudoWorld == nullptr)
    {
        return 0.0;
    }
    const fudo::sim::Water& water = *FudoWorld->GetWater();
    const fudo::core::Result<fudo::core::ColumnCoord> column = fudo::core::TryWorldToCell(water.GetSpace(), FudoConversion::ToFudo(Location));
    return column.HasValue() ? FudoConversion::FromFudoLength(water.GetDepth(*column)) : 0.0;
}

bool UFudoWater::IsUnderwater(const FVector& Location) const
{
    return FudoWorld != nullptr && FudoWorld->GetWater()->IsUnderwater(FudoConversion::ToFudo(Location));
}

void UFudoWater::Connect(fudo::world::World& world)
{
    check(world.GetWater() != nullptr);
    FudoWorld = &world;
}

void UFudoWater::Disconnect()
{
    FudoWorld = nullptr;
}
