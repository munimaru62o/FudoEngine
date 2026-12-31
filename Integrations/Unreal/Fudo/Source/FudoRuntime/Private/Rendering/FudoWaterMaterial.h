// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

#include "FudoConversion.h"
#include "Rendering/FudoWaterParametersComponent.h"
#include "World/FudoWater.h"

#include "fudo/water/LowerWaterSurfaceColumn.h"
#include "fudo/water/WaterVelocity.h"

/** Gives the water to a material that reads it with FudoWater.ush, with the parameters that UFudoWaterParametersComponent describes. */
namespace FudoWaterMaterial
{
/** Whether a material has a texture parameter. */
[[nodiscard]] inline bool HasTextureParameter(const UMaterialInterface& material, const FName& name)
{
    UTexture* texture = nullptr;
    return material.GetTextureParameterValue(FHashedMaterialParameterInfo(name), texture);
}

/**
 * @param bounds       The area that the textures cover, seen from above (cm).
 * @param otherHeights Null leaves the parameter as it is.
 */
inline void SetParameters(UMaterialInstanceDynamic& material, UTexture* surface, UTexture* otherHeights, const FBox2D& bounds)
{
    material.SetTextureParameterValue(UFudoWaterParametersComponent::SurfaceParameterName, surface);
    if (otherHeights != nullptr)
    {
        material.SetTextureParameterValue(UFudoWaterParametersComponent::OtherHeightsParameterName, otherHeights);
    }
    material.SetVectorParameterValue(
        UFudoWaterParametersComponent::BoundsParameterName, FLinearColor(bounds.Min.X, bounds.Min.Y, bounds.GetSize().X, bounds.GetSize().Y));
    material.SetScalarParameterValue(UFudoWaterParametersComponent::FullyWetDepthParameterName, UFudoWater::GetFullyWetDepth());
}

/**
 * The water of a column for a texture with the channels of UFudoWater::GetSurfaceTexture.
 *
 * @param level In double, so a small depth on high ground is not rounded away.
 */
[[nodiscard]] inline FLinearColor MakeSurfacePixel(double level, float depth, const fudo::water::WaterVelocity& velocity)
{
    const FVector converted = FudoConversion::FromFudoWaterVelocity(velocity);
    return FLinearColor(static_cast<float>(FudoConversion::FromFudoLength(level)),
        static_cast<float>(FudoConversion::FromFudoLength(depth)),
        static_cast<float>(converted.X),
        static_cast<float>(converted.Y));
}

/** A range of heights for a texture (cm): X the lowest, Y the highest. */
[[nodiscard]] inline FVector2f MakeHeights(const fudo::water::WaterSurfaceHeights& heights)
{
    // A height can be infinite, e.g. where a space is open to the sky. Far beyond any height, but still a finite number for the shader
    constexpr double Highest = 1.0e30;
    return FVector2f(static_cast<float>(FMath::Clamp(FudoConversion::FromFudoLength(heights.Floor), -Highest, Highest)),
        static_cast<float>(FMath::Clamp(FudoConversion::FromFudoLength(heights.Ceiling), -Highest, Highest)));
}
} // namespace FudoWaterMaterial
