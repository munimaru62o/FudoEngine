// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoDebugView.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

const FName AFudoDebugView::ColorParameterName(TEXT("Color"));

AFudoDebugView::AFudoDebugView()
{
    PrimaryActorTick.bCanEverTick = false;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

    static ConstructorHelpers::FObjectFinder<UStaticMesh> cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    CubeMesh = cube.Object;
}

UInstancedStaticMeshComponent* AFudoDebugView::CreateCubes(UMaterialInterface* material)
{
    return CreateInstances(CubeMesh, material);
}

UInstancedStaticMeshComponent* AFudoDebugView::CreateInstances(UStaticMesh* mesh, UMaterialInterface* material)
{
    UInstancedStaticMeshComponent* component = NewObject<UInstancedStaticMeshComponent>(this);
    component->SetStaticMesh(mesh);
    component->SetMaterial(0, material);
    component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    // A debug view needs no shadows, which would draw every cube again for each shadow
    component->SetCastShadow(false);
    component->SetupAttachment(RootComponent);
    component->RegisterComponent();
    return component;
}

double AFudoDebugView::GetCubeSize() const
{
    return CubeMesh->GetBoundingBox().GetSize().X;
}
