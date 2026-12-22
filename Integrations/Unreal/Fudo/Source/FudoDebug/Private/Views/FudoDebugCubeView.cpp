// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Views/FudoDebugCubeView.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

AFudoDebugCubeView::AFudoDebugCubeView()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    CubeMesh = cube.Object;

    static ConstructorHelpers::FObjectFinder<UMaterialInterface> material(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    CubeMaterial = material.Object;
}

UInstancedStaticMeshComponent* AFudoDebugCubeView::CreateCubes(UMaterialInterface* material)
{
    UInstancedStaticMeshComponent* component = NewObject<UInstancedStaticMeshComponent>(this);
    component->SetStaticMesh(CubeMesh);
    component->SetMaterial(0, material);
    component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    // A debug view needs no shadows, which would draw every cube again for each shadow
    component->SetCastShadow(false);
    // Nor may it change the world it shows: out of the distance fields, which e.g. Niagara collides particles with,
    // and out of the lighting of the scene around it. Set before RegisterComponent, which builds the render state from them
    component->bAffectDistanceFieldLighting = false;
    component->bAffectDynamicIndirectLighting = false;
    component->SetupAttachment(RootComponent);
    component->RegisterComponent();
    return component;
}

UMaterialInstanceDynamic* AFudoDebugCubeView::CreateCubeMaterial(const FLinearColor& color)
{
    UMaterialInstanceDynamic* material = UMaterialInstanceDynamic::Create(CubeMaterial, this);
    // The parameter that sets the color of the engine's basic material
    material->SetVectorParameterValue(TEXT("Color"), color);
    return material;
}

double AFudoDebugCubeView::GetCubeSize() const
{
    return CubeMesh->GetBoundingBox().GetSize().X;
}
