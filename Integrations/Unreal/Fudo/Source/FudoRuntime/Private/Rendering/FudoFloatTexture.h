// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture2D.h"
#include "PixelFormat.h"
#include "RHITypes.h"
#include "Templates/SharedPointer.h"

/** Textures of 32-bit floats that are written again and again, to give values to materials. */
namespace FudoFloatTexture
{
/** Where a pixel is in an array of pixels that goes along X first, then Y. */
[[nodiscard]] inline int32 GetPixelIndex(const FIntPoint& pixel, int32 width)
{
    return pixel.Y * width + pixel.X;
}

/** Makes a texture without any values in it yet. */
[[nodiscard]] inline UTexture2D* Create(const FIntPoint& size, EPixelFormat format, TextureFilter filter, const TCHAR* name)
{
    // The same name can be in use, e.g. by the texture that a larger one replaces
    UTexture2D* texture =
        UTexture2D::CreateTransient(size.X, size.Y, format, MakeUniqueObjectName(GetTransientPackage(), UTexture2D::StaticClass(), name));
    texture->SRGB = false;
    // Values, not colors: a material samples it as linear colors without any decoding
    texture->CompressionSettings = TC_HDR;
    texture->Filter = filter;
    texture->AddressX = TA_Clamp;
    texture->AddressY = TA_Clamp;
    texture->NeverStream = true;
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
} // namespace FudoFloatTexture
