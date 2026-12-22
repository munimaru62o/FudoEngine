// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Views/FudoDebugView.h"

#include "Components/SceneComponent.h"

AFudoDebugView::AFudoDebugView()
{
    PrimaryActorTick.bCanEverTick = false;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}
