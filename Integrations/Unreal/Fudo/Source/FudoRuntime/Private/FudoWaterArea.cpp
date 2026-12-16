// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoWaterArea.h"

#include "Components/BoxComponent.h"

namespace
{
/** The half size of a new box, in centimeters: 32 m x 32 m x 4 m. */
const FVector DefaultAreaExtent(1600.0, 1600.0, 200.0);
} // namespace

AFudoWaterArea::AFudoWaterArea()
{
    PrimaryActorTick.bCanEverTick = false;

    AreaBox = CreateDefaultSubobject<UBoxComponent>(TEXT("AreaBox"));
    AreaBox->SetBoxExtent(DefaultAreaExtent);
    AreaBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    AreaBox->ShapeColor = FColor::Cyan;
    RootComponent = AreaBox;
}

FBox AFudoWaterArea::GetBox() const
{
    return FBox::BuildAABB(AreaBox->GetComponentLocation(), AreaBox->GetScaledBoxExtent());
}
