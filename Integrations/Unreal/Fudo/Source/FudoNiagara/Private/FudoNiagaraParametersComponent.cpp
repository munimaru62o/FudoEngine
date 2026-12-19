// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoNiagaraParametersComponent.h"

#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "Engine/World.h"
#include "FudoNiagaraLog.h"
#include "GameFramework/Actor.h"
#include "Grid/FudoConversion.h"
#include "NiagaraComponent.h"
#include "NiagaraTypes.h"
#include "World/FudoWater.h"
#include "World/FudoWind.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/sim/water/Water.h"

const FName UFudoNiagaraParametersComponent::WindVelocityParameterName(TEXT("FudoWindVelocity"));
const FName UFudoNiagaraParametersComponent::WindBoundsMinParameterName(TEXT("FudoWindBoundsMin"));
const FName UFudoNiagaraParametersComponent::WindBoundsSizeParameterName(TEXT("FudoWindBoundsSize"));
const FName UFudoNiagaraParametersComponent::WaterSurfaceParameterName(TEXT("FudoWaterSurface"));
const FName UFudoNiagaraParametersComponent::WaterBoundsMinParameterName(TEXT("FudoWaterBoundsMin"));
const FName UFudoNiagaraParametersComponent::WaterBoundsSizeParameterName(TEXT("FudoWaterBoundsSize"));
const FName UFudoNiagaraParametersComponent::WaterFullyWetDepthParameterName(TEXT("FudoWaterFullyWetDepth"));

namespace
{
/** Whether the system of a Niagara component has a user parameter of the texture type. */
bool HasTextureParameter(UNiagaraComponent& niagara, FName name)
{
    // The store finds a user parameter by its name without "User."
    return niagara.GetOverrideParameters().FindParameterOffset(FNiagaraVariableBase(FNiagaraTypeDefinition::GetUTextureDef(), name)) != nullptr;
}
} // namespace

UFudoNiagaraParametersComponent::UFudoNiagaraParametersComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

int32 UFudoNiagaraParametersComponent::UpdateNiagaraComponents()
{
    const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    UFudoWind* wind = subsystem != nullptr ? subsystem->GetWind() : nullptr;
    UFudoWater* water = subsystem != nullptr ? subsystem->GetWater() : nullptr;
    // Asked only if a system reads them, so a level without wind or water does not create the other texture for nothing
    UVolumeTexture* windTexture = nullptr;
    UTexture2D* waterTexture = nullptr;

    int32 updatedCount = 0;
    TInlineComponentArray<UNiagaraComponent*> niagaras(GetOwner());
    for (UNiagaraComponent* niagara : niagaras)
    {
        bool isUpdated = false;
        if (HasTextureParameter(*niagara, WindVelocityParameterName))
        {
            windTexture = windTexture != nullptr ? windTexture : (wind != nullptr ? wind->GetVelocityTexture() : nullptr);
            if (windTexture != nullptr)
            {
                const FBox bounds = wind->GetVelocityBounds();
                niagara->SetVariableTexture(WindVelocityParameterName, windTexture);
                niagara->SetVariablePosition(WindBoundsMinParameterName, bounds.Min);
                niagara->SetVariableVec3(WindBoundsSizeParameterName, bounds.GetSize());
                isUpdated = true;
            }
            else
            {
                // Not a warning: a system may read both, in a level that has only one of them
                UE_LOG(LogFudoNiagara, Log, TEXT("%s: there is no wind to give %s"), *GetPathName(), *niagara->GetPathName());
            }
        }
        if (HasTextureParameter(*niagara, WaterSurfaceParameterName))
        {
            waterTexture = waterTexture != nullptr ? waterTexture : (water != nullptr ? water->GetSurfaceTexture() : nullptr);
            if (waterTexture != nullptr)
            {
                const FBox2D bounds = water->GetSurfaceBounds();
                niagara->SetVariableTexture(WaterSurfaceParameterName, waterTexture);
                niagara->SetVariablePosition(WaterBoundsMinParameterName, FVector(bounds.Min, 0.0));
                niagara->SetVariableVec2(WaterBoundsSizeParameterName, bounds.GetSize());
                niagara->SetVariableFloat(
                    WaterFullyWetDepthParameterName, static_cast<float>(FudoConversion::FromFudoLength(fudo::sim::FullyWetDepth)));
                isUpdated = true;
            }
            else
            {
                UE_LOG(LogFudoNiagara, Log, TEXT("%s: there is no water to give %s"), *GetPathName(), *niagara->GetPathName());
            }
        }
        updatedCount += isUpdated ? 1 : 0;
    }
    return updatedCount;
}

void UFudoNiagaraParametersComponent::BeginPlay()
{
    Super::BeginPlay();
    UpdateNiagaraComponents();
}
