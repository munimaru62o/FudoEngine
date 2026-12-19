// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWind.h"

#include "FudoLog.h"
#include "Grid/FudoConversion.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindCommand.h"
#include "fudo/sim/wind/WindVelocity.h"

namespace
{
FVector FromFudoVelocity(const fudo::sim::WindVelocity& velocity)
{
    return FVector(
        FudoConversion::FromFudoLength(velocity.X), FudoConversion::FromFudoLength(velocity.Y), FudoConversion::FromFudoLength(velocity.Z));
}
} // namespace

bool UFudoWind::EnqueueSetAmbientWind(const FVector& Velocity)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueSetAmbientWind: the Fudo world of this wind has ended"));
        return false;
    }
    const fudo::sim::SetAmbientWindCommand command{
        fudo::sim::WindVelocity{
            static_cast<float>(FudoConversion::ToFudoLength(Velocity.X)),
            static_cast<float>(FudoConversion::ToFudoLength(Velocity.Y)),
            static_cast<float>(FudoConversion::ToFudoLength(Velocity.Z)),
        },
    };
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        LogFudoError(TEXT("EnqueueSetAmbientWind"), result.GetError());
        return false;
    }
    return true;
}

FVector UFudoWind::GetAmbientWind() const
{
    return FudoWorld != nullptr ? FromFudoVelocity(FudoWorld->GetWind()->GetAmbientWind()) : FVector::ZeroVector;
}

bool UFudoWind::IsInArea(const FVector& Location) const
{
    if (FudoWorld == nullptr)
    {
        return false;
    }
    const fudo::sim::Wind& wind = *FudoWorld->GetWind();
    const fudo::core::Result<fudo::core::CellCoord> cell = fudo::core::TryWorldToCell(wind.GetSpace(), FudoConversion::ToFudo(Location));
    return cell.HasValue() && wind.TryGetSolidShare(*cell) != nullptr;
}

FVector UFudoWind::FindVelocity(const FVector& Location) const
{
    return FudoWorld != nullptr ? FromFudoVelocity(FudoWorld->GetWind()->FindVelocity(FudoConversion::ToFudo(Location))) : FVector::ZeroVector;
}

void UFudoWind::Connect(fudo::world::World& world)
{
    check(world.GetWind() != nullptr);
    FudoWorld = &world;
}

void UFudoWind::Disconnect()
{
    FudoWorld = nullptr;
}
