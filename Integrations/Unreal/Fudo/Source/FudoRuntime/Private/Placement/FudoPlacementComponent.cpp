// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Placement/FudoPlacementComponent.h"

#include "Engine/World.h"
#include "World/FudoWorldSubsystem.h"

UFudoPlacementComponent::UFudoPlacementComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    bAutoActivate = true;
    // Only a box to see and to scale
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetGenerateOverlapEvents(false);
    SetCanEverAffectNavigation(false);
}

void UFudoPlacementComponent::Activate(bool bReset)
{
    Super::Activate(bReset);
    // The first activation comes before BeginPlay, which places it then
    if (bReset || !IsPlaced())
    {
        UpdatePlacement();
    }
}

void UFudoPlacementComponent::Deactivate()
{
    Super::Deactivate();
    if (!IsActive())
    {
        RemovePlacement();
    }
}

void UFudoPlacementComponent::UpdatePlacement()
{
    RemovePlacement();
    if (!HasBegunPlay() || !IsActive())
    {
        return;
    }
    if (const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>(); subsystem != nullptr)
    {
        PlacementId = PlaceInFudoWorld(*subsystem, CalcBounds(GetComponentTransform()).GetBox());
    }
}

void UFudoPlacementComponent::BeginPlay()
{
    Super::BeginPlay();
    UpdatePlacement();
}

void UFudoPlacementComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    RemovePlacement();
    Super::EndPlay(EndPlayReason);
}

void UFudoPlacementComponent::RemovePlacement()
{
    if (!IsPlaced())
    {
        return;
    }
    if (const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>(); subsystem != nullptr)
    {
        RemoveFromFudoWorld(*subsystem, PlacementId);
    }
    PlacementId = 0;
}
