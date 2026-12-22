// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Placement/FudoWaterDrainComponent.h"

#include "FudoLog.h"
#include "World/FudoWater.h"
#include "World/FudoWorldSubsystem.h"

UFudoWaterDrainComponent::UFudoWaterDrainComponent()
{
    InitBoxExtent(FVector(100.0, 100.0, 50.0));
    ShapeColor = FColor(255, 120, 0);
}

int32 UFudoWaterDrainComponent::PlaceInFudoWorld(const UFudoWorldSubsystem& subsystem, const FBox& box)
{
    UFudoWater* water = subsystem.GetWater();
    if (water == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the level has no water"), *GetPathName());
        return 0;
    }
    return water->AddDrain(this, box);
}

void UFudoWaterDrainComponent::RemoveFromFudoWorld(const UFudoWorldSubsystem& subsystem, int32 id)
{
    if (UFudoWater* water = subsystem.GetWater(); water != nullptr)
    {
        water->RemoveDrain(id);
    }
}
