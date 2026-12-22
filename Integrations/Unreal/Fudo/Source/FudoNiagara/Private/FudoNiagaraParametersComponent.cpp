// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoNiagaraParametersComponent.h"

#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "Engine/World.h"
#include "FudoConversion.h"
#include "FudoNiagaraLog.h"
#include "GameFramework/Actor.h"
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

/**
 * Gives a Niagara component the wind, if its system reads it and there is a wind (nullptr for none).
 * The texture is asked for only then, so a level whose systems do not read the wind does not create it for nothing.
 *
 * @return Whether the wind was given.
 */
bool TryGiveWind(UNiagaraComponent& niagara, UFudoWind* wind)
{
    if (!HasTextureParameter(niagara, UFudoNiagaraParametersComponent::WindVelocityParameterName))
    {
        return false;
    }
    UVolumeTexture* texture = wind != nullptr ? wind->GetVelocityTexture() : nullptr;
    if (texture == nullptr)
    {
        // Not a warning: a system may read both the wind and the water, in a level that has only one of them
        UE_LOG(LogFudoNiagara, Log, TEXT("There is no wind to give %s"), *niagara.GetPathName());
        return false;
    }
    const FBox bounds = wind->GetVelocityBounds();
    niagara.SetVariableTexture(UFudoNiagaraParametersComponent::WindVelocityParameterName, texture);
    niagara.SetVariablePosition(UFudoNiagaraParametersComponent::WindBoundsMinParameterName, bounds.Min);
    niagara.SetVariableVec3(UFudoNiagaraParametersComponent::WindBoundsSizeParameterName, bounds.GetSize());
    return true;
}

/** Gives a Niagara component the water, in the same way as TryGiveWind. */
bool TryGiveWater(UNiagaraComponent& niagara, UFudoWater* water)
{
    if (!HasTextureParameter(niagara, UFudoNiagaraParametersComponent::WaterSurfaceParameterName))
    {
        return false;
    }
    UTexture2D* texture = water != nullptr ? water->GetSurfaceTexture() : nullptr;
    if (texture == nullptr)
    {
        // Not a warning, for the same reason as the wind
        UE_LOG(LogFudoNiagara, Log, TEXT("There is no water to give %s"), *niagara.GetPathName());
        return false;
    }
    const FBox2D bounds = water->GetSurfaceBounds();
    const float fullyWetDepth = static_cast<float>(FudoConversion::FromFudoLength(fudo::sim::FullyWetDepth));
    niagara.SetVariableTexture(UFudoNiagaraParametersComponent::WaterSurfaceParameterName, texture);
    niagara.SetVariablePosition(UFudoNiagaraParametersComponent::WaterBoundsMinParameterName, FVector(bounds.Min, 0.0));
    niagara.SetVariableVec2(UFudoNiagaraParametersComponent::WaterBoundsSizeParameterName, bounds.GetSize());
    niagara.SetVariableFloat(UFudoNiagaraParametersComponent::WaterFullyWetDepthParameterName, fullyWetDepth);
    return true;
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

    int32 updatedCount = 0;
    TInlineComponentArray<UNiagaraComponent*> niagaras(GetOwner());
    for (UNiagaraComponent* niagara : niagaras)
    {
        const bool isWindGiven = TryGiveWind(*niagara, wind);
        const bool isWaterGiven = TryGiveWater(*niagara, water);
        updatedCount += isWindGiven || isWaterGiven ? 1 : 0;
    }
    return updatedCount;
}

void UFudoNiagaraParametersComponent::BeginPlay()
{
    Super::BeginPlay();
    UpdateNiagaraComponents();
}
