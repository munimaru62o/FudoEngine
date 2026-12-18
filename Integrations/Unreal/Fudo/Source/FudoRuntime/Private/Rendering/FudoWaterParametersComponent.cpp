// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Rendering/FudoWaterParametersComponent.h"

#include "Components/MeshComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "FudoLog.h"
#include "GameFramework/Actor.h"
#include "Grid/FudoConversion.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "World/FudoWater.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/sim/water/Water.h"

const FName UFudoWaterParametersComponent::SurfaceParameterName(TEXT("FudoWaterSurface"));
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
    const FLinearColor boundsValue(bounds.Min.X, bounds.Min.Y, bounds.GetSize().X, bounds.GetSize().Y);
    const float fullyWetDepth = static_cast<float>(FudoConversion::FromFudoLength(fudo::sim::FullyWetDepth));

    int32 updatedCount = 0;
    TInlineComponentArray<UMeshComponent*> meshes(GetOwner());
    for (UMeshComponent* mesh : meshes)
    {
        for (int32 index = 0; index < mesh->GetNumMaterials(); ++index)
        {
            // Only the materials that read the water, so the others are not made dynamic for nothing
            const UMaterialInterface* material = mesh->GetMaterial(index);
            UTexture* currentTexture = nullptr;
            if (material == nullptr || !material->GetTextureParameterValue(FHashedMaterialParameterInfo(SurfaceParameterName), currentTexture))
            {
                continue;
            }
            UMaterialInstanceDynamic* materialInstance = mesh->CreateDynamicMaterialInstance(index);
            materialInstance->SetTextureParameterValue(SurfaceParameterName, texture);
            materialInstance->SetVectorParameterValue(BoundsParameterName, boundsValue);
            materialInstance->SetScalarParameterValue(FullyWetDepthParameterName, fullyWetDepth);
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
