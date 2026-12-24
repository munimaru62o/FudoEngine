// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Rendering/FudoWaterParametersComponent.h"

#include "Components/MeshComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "FudoLog.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Rendering/FudoLowerWaterSurfaceComponent.h"
#include "Rendering/FudoWaterMaterial.h"
#include "World/FudoWater.h"
#include "World/FudoWorldSubsystem.h"

const FName UFudoWaterParametersComponent::SurfaceParameterName(TEXT("FudoWaterSurface"));
const FName UFudoWaterParametersComponent::OtherHeightsParameterName(TEXT("FudoWaterOtherHeights"));
const FName UFudoWaterParametersComponent::BoundsParameterName(TEXT("FudoWaterBounds"));
const FName UFudoWaterParametersComponent::FullyWetDepthParameterName(TEXT("FudoWaterFullyWetDepth"));

UFudoWaterParametersComponent::UFudoWaterParametersComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

int32 UFudoWaterParametersComponent::UpdateMaterials()
{
    const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    UFudoWater* water = subsystem != nullptr ? subsystem->GetWater() : nullptr;
    UTexture2D* texture = water != nullptr ? water->GetSurfaceTexture() : nullptr;
    if (texture == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: there is no water to give the materials"), *GetPathName());
        return 0;
    }
    const FBox2D bounds = water->GetSurfaceBounds();

    int32 updatedCount = 0;
    TInlineComponentArray<UMeshComponent*> meshes(GetOwner());
    for (UMeshComponent* mesh : meshes)
    {
        if (UFudoLowerWaterSurfaceComponent::IsLowerSurfaceMesh(*mesh))
        {
            continue;
        }
        for (int32 index = 0; index < mesh->GetNumMaterials(); ++index)
        {
            // Only the materials that read the water, so the others are not made dynamic for nothing
            const UMaterialInterface* material = mesh->GetMaterial(index);
            if (material == nullptr || !FudoWaterMaterial::HasTextureParameter(*material, SurfaceParameterName))
            {
                continue;
            }
            // Made only if a material reads it
            UTexture2D* otherHeights =
                FudoWaterMaterial::HasTextureParameter(*material, OtherHeightsParameterName) ? water->GetOtherHeightsTexture() : nullptr;
            FudoWaterMaterial::SetParameters(*mesh->CreateDynamicMaterialInstance(index), texture, otherHeights, bounds);
            ++updatedCount;
        }
    }
    return updatedCount;
}

void UFudoWaterParametersComponent::BeginPlay()
{
    Super::BeginPlay();
    UpdateMaterials();
}
