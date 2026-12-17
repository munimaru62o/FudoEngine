// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Areas/FudoArea.h"

#include "Components/BoxComponent.h"

namespace
{
/** The half size of a new box, in centimeters: 32 m x 32 m x 4 m. */
const FVector DefaultAreaExtent(1600.0, 1600.0, 200.0);
} // namespace

AFudoArea::AFudoArea()
{
    PrimaryActorTick.bCanEverTick = false;

    AreaBox = CreateDefaultSubobject<UBoxComponent>(TEXT("AreaBox"));
    AreaBox->SetBoxExtent(DefaultAreaExtent);
    AreaBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RootComponent = AreaBox;
}

FBox AFudoArea::GetBox() const
{
    return FBox::BuildAABB(AreaBox->GetComponentLocation(), AreaBox->GetScaledBoxExtent());
}
