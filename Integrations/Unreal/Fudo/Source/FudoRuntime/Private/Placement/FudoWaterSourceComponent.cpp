// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Placement/FudoWaterSourceComponent.h"

#include "FudoLog.h"
#include "World/FudoWater.h"
#include "World/FudoWorldSubsystem.h"

UFudoWaterSourceComponent::UFudoWaterSourceComponent()
{
    InitBoxExtent(FVector(100.0, 100.0, 50.0));
    ShapeColor = FColor(0, 160, 255);
}

void UFudoWaterSourceComponent::SetCubicMetersPerSecond(float NewCubicMetersPerSecond)
{
    CubicMetersPerSecond = NewCubicMetersPerSecond;
    UpdatePlacement();
}

int32 UFudoWaterSourceComponent::PlaceInFudoWorld(const UFudoWorldSubsystem& subsystem, const FBox& box)
{
    UFudoWater* water = subsystem.GetWater();
    if (water == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the level has no water"), *GetPathName());
        return 0;
    }
    return water->AddSource(this, box, CubicMetersPerSecond);
}

void UFudoWaterSourceComponent::RemoveFromFudoWorld(const UFudoWorldSubsystem& subsystem, int32 id)
{
    if (UFudoWater* water = subsystem.GetWater(); water != nullptr)
    {
        water->RemoveSource(id);
    }
}
