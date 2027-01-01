// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "PixelFormat.h"
#include "RHICommandList.h"
#include "RHITypes.h"
#include "RenderingThread.h"
#include "Templates/SharedPointer.h"
#include "TextureResource.h"

/** Textures of 32-bit floats that are written again and again, to give values to materials and Niagara. */
namespace FudoFloatTexture
{
/** Where a pixel is in an array of pixels that goes along X first, then Y. */
[[nodiscard]] inline int32 GetPixelIndex(const FIntPoint& pixel, int32 width)
{
    return pixel.Y * width + pixel.X;
}

/**
 * A name for a new texture that no other one has.
 * The plain name can be in use, e.g. by the texture that a larger one replaces, or by the one of another world.
 * A new object with the name of an old one would replace it in place, even while something still uses it.
 */
[[nodiscard]] inline FName MakeUniqueName(const UClass* textureClass, const TCHAR* name)
{
    return MakeUniqueObjectName(GetTransientPackage(), textureClass, name);
}

/** The settings that do not depend on the kind of the texture. They must be set before UpdateResource. */
inline void ApplySettings(UTexture& texture, TextureFilter filter)
{
    texture.SRGB = false;
    // Values, not colors: a shader samples it as linear colors without any decoding
    texture.CompressionSettings = TC_HDR;
    texture.Filter = filter;
    texture.NeverStream = true;
}

/** Makes a texture without any values in it yet. */
[[nodiscard]] inline UTexture2D* Create(const FIntPoint& size, EPixelFormat format, TextureFilter filter, const TCHAR* name)
{
    UTexture2D* texture = UTexture2D::CreateTransient(size.X, size.Y, format, MakeUniqueName(UTexture2D::StaticClass(), name));
    ApplySettings(*texture, filter);
    texture->AddressX = TA_Clamp;
    texture->AddressY = TA_Clamp;
    texture->UpdateResource();
    return texture;
}

/** Makes a volume texture without any values in it yet. */
[[nodiscard]] inline UVolumeTexture* CreateVolume(const FIntVector& size, EPixelFormat format, TextureFilter filter, const TCHAR* name)
{
    UVolumeTexture* texture = UVolumeTexture::CreateTransient(size.X, size.Y, size.Z, format, MakeUniqueName(UVolumeTexture::StaticClass(), name));
    ApplySettings(*texture, filter);
    texture->AddressMode = TA_Clamp;
    texture->UpdateResource();
    return texture;
}

/**
 * Writes pixels into a rectangle of a texture.
 *
 * @tparam T A pixel in the format of the texture.
 * @param firstPixel The corner of the rectangle with the lowest X and Y.
 * @param width      The pixels of the rectangle along X.
 * @param pixels     As many rows of that width as there are to write.
 */
template <class T>
void WriteRegion(UTexture2D& texture, const FIntPoint& firstPixel, int32 width, TArray<T> pixels)
{
    check(pixels.Num() > 0 && pixels.Num() % width == 0);
    // Kept until the render thread has copied them
    const TSharedRef<TArray<T>> keptPixels = MakeShared<TArray<T>>(MoveTemp(pixels));
    const TSharedRef<FUpdateTextureRegion2D> region =
        MakeShared<FUpdateTextureRegion2D>(firstPixel.X, firstPixel.Y, 0, 0, width, keptPixels->Num() / width);
    texture.UpdateTextureRegions(0,
        1,
        &region.Get(),
        width * sizeof(T),
        sizeof(T),
        reinterpret_cast<uint8*>(keptPixels->GetData()),
        [keptPixels, region](uint8*, const FUpdateTextureRegion2D*) {});
}

/** Writes pixels into whole rows of a texture, from the first row. There must be as many full rows as there are to write. */
template <class T>
void WriteRows(UTexture2D& texture, TArray<T> pixels)
{
    WriteRegion(texture, FIntPoint::ZeroValue, texture.GetSizeX(), MoveTemp(pixels));
}

/**
 * Writes every texel of a volume texture.
 *
 * @tparam T A texel in the format of the texture.
 * @param texels Along X first, then Y, then Z.
 */
template <class T>
void WriteVolume(UVolumeTexture& texture, TArray<T> texels)
{
    const FIntVector size(texture.GetSizeX(), texture.GetSizeY(), texture.GetSizeZ());
    check(texels.Num() == size.X * size.Y * size.Z);
    FTextureResource* resource = texture.GetResource();
    if (resource == nullptr)
    {
        // Nothing is drawn, e.g. on a dedicated server
        return;
    }
    // The render thread releases the resource only after the commands queued before, so it is still there when this runs
    ENQUEUE_RENDER_COMMAND(FudoWriteVolumeTexture)
    ([resource, texels = MoveTemp(texels), size](FRHICommandListImmediate& rhiCommandList) {
        FRHITexture* rhiTexture = resource->GetTextureRHI();
        if (rhiTexture == nullptr)
        {
            return;
        }
        constexpr uint32 BytesPerTexel = sizeof(T);
        const FUpdateTextureRegion3D region(0, 0, 0, 0, 0, 0, size.X, size.Y, size.Z);
        rhiCommandList.UpdateTexture3D(
            rhiTexture, 0, region, size.X * BytesPerTexel, size.X * size.Y * BytesPerTexel, reinterpret_cast<const uint8*>(texels.GetData()));
    });
}
} // namespace FudoFloatTexture
