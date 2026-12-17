// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Areas/FudoArea.h"

#include "Components/BoxComponent.h"
#include "FudoLog.h"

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
    UE_CLOG(!GetActorRotation().IsNearlyZero(), LogFudo, Warning, TEXT("%s: the box is rotated, but it is used as if it were not"), *GetName());
    return FBox::BuildAABB(AreaBox->GetComponentLocation(), AreaBox->GetScaledBoxExtent());
}
