// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoNiagaraParametersComponent.h"

#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "Engine/World.h"
#include "FudoNiagaraLog.h"
#include "GameFramework/Actor.h"
#include "NiagaraComponent.h"
#include "NiagaraTypes.h"
#include "World/FudoLowerWaterTextures.h"
#include "World/FudoWater.h"
#include "World/FudoWind.h"
#include "World/FudoWorldSubsystem.h"

const FName UFudoNiagaraParametersComponent::WindVelocityParameterName(TEXT("FudoWindVelocity"));
const FName UFudoNiagaraParametersComponent::WindBoundsMinParameterName(TEXT("FudoWindBoundsMin"));
const FName UFudoNiagaraParametersComponent::WindBoundsSizeParameterName(TEXT("FudoWindBoundsSize"));
const FName UFudoNiagaraParametersComponent::WaterSurfaceParameterName(TEXT("FudoWaterSurface"));
const FName UFudoNiagaraParametersComponent::WaterBoundsMinParameterName(TEXT("FudoWaterBoundsMin"));
const FName UFudoNiagaraParametersComponent::WaterBoundsSizeParameterName(TEXT("FudoWaterBoundsSize"));
const FName UFudoNiagaraParametersComponent::WaterFullyWetDepthParameterName(TEXT("FudoWaterFullyWetDepth"));
const FName UFudoNiagaraParametersComponent::WaterLowerPixelsParameterName(TEXT("FudoWaterLowerPixels"));
const FName UFudoNiagaraParametersComponent::WaterLowerSurfaceParameterName(TEXT("FudoWaterLowerSurface"));
const FName UFudoNiagaraParametersComponent::WaterLowerHeightsParameterName(TEXT("FudoWaterLowerHeights"));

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
    niagara.SetVariableTexture(UFudoNiagaraParametersComponent::WaterSurfaceParameterName, texture);
    niagara.SetVariablePosition(UFudoNiagaraParametersComponent::WaterBoundsMinParameterName, FVector(bounds.Min, 0.0));
    niagara.SetVariableVec2(UFudoNiagaraParametersComponent::WaterBoundsSizeParameterName, bounds.GetSize());
    niagara.SetVariableFloat(UFudoNiagaraParametersComponent::WaterFullyWetDepthParameterName, UFudoWater::GetFullyWetDepth());
    return true;
}

/**
 * Gives a Niagara component the water under the ground, if its system reads it.
 * Without the parameter, the textures are not asked for, since they cost time in each step.
 * Also not without the parameter of TryGiveWater: the shader reads both.
 *
 * @param water The water that TryGiveWater gave.
 * @return The textures, or nullptr if they were not given.
 */
UFudoLowerWaterTextures* TryGiveLowerWater(UNiagaraComponent& niagara, UFudoWater& water)
{
    if (!HasTextureParameter(niagara, UFudoNiagaraParametersComponent::WaterSurfaceParameterName)
        || !HasTextureParameter(niagara, UFudoNiagaraParametersComponent::WaterLowerPixelsParameterName))
    {
        return nullptr;
    }
    UFudoLowerWaterTextures* textures = water.GetLowerTextures();
    if (textures == nullptr)
    {
        // Logged there
        return nullptr;
    }
    niagara.SetVariableTexture(UFudoNiagaraParametersComponent::WaterLowerPixelsParameterName, textures->GetPixelsTexture());
    niagara.SetVariableTexture(UFudoNiagaraParametersComponent::WaterLowerSurfaceParameterName, textures->GetSurfaceTexture());
    niagara.SetVariableTexture(UFudoNiagaraParametersComponent::WaterLowerHeightsParameterName, textures->GetHeightsTexture());
    return textures;
}
} // namespace

UFudoNiagaraParametersComponent::UFudoNiagaraParametersComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

int32 UFudoNiagaraParametersComponent::UpdateNiagaraComponents()
{
    UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    UFudoWind* wind = subsystem != nullptr ? subsystem->GetWind() : nullptr;
    UFudoWater* water = subsystem != nullptr ? subsystem->GetWater() : nullptr;

    LowerSurfaceTexture = nullptr;
    int32 updatedCount = 0;
    TInlineComponentArray<UNiagaraComponent*> niagaras(GetOwner());
    for (UNiagaraComponent* niagara : niagaras)
    {
        const bool isWindGiven = TryGiveWind(*niagara, wind);
        const bool isWaterGiven = TryGiveWater(*niagara, water);
        updatedCount += isWindGiven || isWaterGiven ? 1 : 0;
        if (const UFudoLowerWaterTextures* textures = isWaterGiven ? TryGiveLowerWater(*niagara, *water) : nullptr; textures != nullptr)
        {
            LowerSurfaceTexture = textures->GetSurfaceTexture();
        }
    }
    if (LowerSurfaceTexture != nullptr && !SteppedHandle.IsValid())
    {
        SteppedHandle = subsystem->OnStepped.AddUObject(this, &UFudoNiagaraParametersComponent::UpdateLowerWater);
    }
    return updatedCount;
}

void UFudoNiagaraParametersComponent::BeginPlay()
{
    Super::BeginPlay();
    UpdateNiagaraComponents();
}

void UFudoNiagaraParametersComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>(); subsystem != nullptr && SteppedHandle.IsValid())
    {
        subsystem->OnStepped.Remove(SteppedHandle);
    }
    SteppedHandle.Reset();
    Super::EndPlay(EndPlayReason);
}

void UFudoNiagaraParametersComponent::UpdateLowerWater()
{
    UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    UFudoWater* water = subsystem != nullptr ? subsystem->GetWater() : nullptr;
    if (LowerSurfaceTexture == nullptr || water == nullptr)
    {
        return;
    }
    // It was created when it was given, and the heights texture is replaced together with it
    UTexture2D* texture = water->GetLowerTextures()->GetSurfaceTexture();
    if (texture == LowerSurfaceTexture)
    {
        return;
    }
    LowerSurfaceTexture = texture;
    TInlineComponentArray<UNiagaraComponent*> niagaras(GetOwner());
    for (UNiagaraComponent* niagara : niagaras)
    {
        TryGiveLowerWater(*niagara, *water);
    }
}
