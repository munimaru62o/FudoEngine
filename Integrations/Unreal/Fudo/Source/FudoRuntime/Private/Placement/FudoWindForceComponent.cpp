// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Placement/FudoWindForceComponent.h"

#include "Components/ArrowComponent.h"
#include "Engine/World.h"
#include "FudoLog.h"
#include "World/FudoWind.h"
#include "World/FudoWorldSubsystem.h"

UFudoWindForceComponent::UFudoWindForceComponent()
{
    InitBoxExtent(FVector(200.0, 200.0, 200.0));
    ShapeColor = FColor(120, 255, 120);
}

void UFudoWindForceComponent::SetSpeed(float NewSpeed)
{
    Speed = NewSpeed;
    UpdatePlacement();
}

void UFudoWindForceComponent::SetRate(float NewRate)
{
    Rate = NewRate;
    UpdatePlacement();
}

#if WITH_EDITOR
void UFudoWindForceComponent::OnRegister()
{
    Super::OnRegister();
    if (DirectionArrow != nullptr || GetOwner() == nullptr || GetWorld()->IsGameWorld())
    {
        return;
    }
    // Made here like the sprites of the engine's components (USceneComponent::CreateSpriteComponent), so it is never saved
    DirectionArrow = NewObject<UArrowComponent>(GetOwner(), NAME_None, (GetFlags() & RF_Transactional) | RF_Transient | RF_TextExportTransient);
    DirectionArrow->SetIsVisualizationComponent(true);
    DirectionArrow->CreationMethod = CreationMethod;
    DirectionArrow->ArrowColor = ShapeColor;
    DirectionArrow->ArrowSize = 4.0f;
    // The arrow keeps its size when the box is scaled
    DirectionArrow->SetUsingAbsoluteScale(true);
    DirectionArrow->SetupAttachment(this);
    DirectionArrow->RegisterComponent();
}

void UFudoWindForceComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
    if (DirectionArrow != nullptr)
    {
        DirectionArrow->DestroyComponent();
        DirectionArrow = nullptr;
    }
    Super::OnComponentDestroyed(bDestroyingHierarchy);
}
#endif

int32 UFudoWindForceComponent::PlaceInFudoWorld(const UFudoWorldSubsystem& subsystem, const FBox& box)
{
    UFudoWind* wind = subsystem.GetWind();
    if (wind == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the level has no wind"), *GetPathName());
        return 0;
    }
    return wind->AddForce(this, box, GetForwardVector() * Speed, Rate);
}

void UFudoWindForceComponent::RemoveFromFudoWorld(const UFudoWorldSubsystem& subsystem, int32 id)
{
    if (UFudoWind* wind = subsystem.GetWind(); wind != nullptr)
    {
        wind->RemoveForce(id);
    }
}
