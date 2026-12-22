// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Views/FudoDebugCubes.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

void FFudoDebugCubes::Load()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> mesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
    Mesh = mesh.Object;

    static ConstructorHelpers::FObjectFinder<UMaterialInterface> material(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    Material = material.Object;
}

UInstancedStaticMeshComponent* FFudoDebugCubes::CreateComponent(AActor& owner, UMaterialInterface* material) const
{
    UInstancedStaticMeshComponent* component = NewObject<UInstancedStaticMeshComponent>(&owner);
    component->SetStaticMesh(Mesh);
    component->SetMaterial(0, material);
    component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    // A debug view needs no shadows, which would draw every cube again for each shadow
    component->SetCastShadow(false);
    // Nor may it change the world it shows: out of the distance fields, which e.g. Niagara collides particles with,
    // and out of the lighting of the scene around it. Set before RegisterComponent, which builds the render state from them
    component->bAffectDistanceFieldLighting = false;
    component->bAffectDynamicIndirectLighting = false;
    component->SetupAttachment(owner.GetRootComponent());
    component->RegisterComponent();
    return component;
}

UMaterialInstanceDynamic* FFudoDebugCubes::CreateMaterial(AActor& owner, const FLinearColor& color) const
{
    UMaterialInstanceDynamic* material = UMaterialInstanceDynamic::Create(Material, &owner);
    // The parameter that sets the color of the engine's basic material
    material->SetVectorParameterValue(TEXT("Color"), color);
    return material;
}

double FFudoDebugCubes::GetSize() const
{
    return Mesh->GetBoundingBox().GetSize().X;
}
