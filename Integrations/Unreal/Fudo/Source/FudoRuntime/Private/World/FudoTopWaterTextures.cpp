// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoTopWaterTextures.h"

#include "Engine/Texture2D.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "RenderUtils.h"
#include "Rendering/FudoFloatTexture.h"
#include "Rendering/FudoWaterMaterial.h"

#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/HeightRange.h"
#include "fudo/water/Water.h"
#include "fudo/water/WaterVelocity.h"

bool UFudoTopWaterTextures::SetUp(const fudo::water::Water& water, const FIntPoint& firstColumn, const FInt64Point& columnCounts)
{
    const int32 maxSize = static_cast<int32>(GetMax2DTextureDimension());
    if (columnCounts.X > maxSize || columnCounts.Y > maxSize)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("The water has no textures: it has %lld x %lld columns, more than a texture can have (%d)"),
            columnCounts.X,
            columnCounts.Y,
            maxSize);
        return false;
    }
    FirstColumn = firstColumn;
    ColumnCounts = FIntPoint(static_cast<int32>(columnCounts.X), static_cast<int32>(columnCounts.Y));

    // --- The chunk at each place ---
    const int32 chunkSize = fudo::core::GetChunkSizeInCells(water.GetSpace());
    const FIntPoint chunkCounts = ColumnCounts / chunkSize;
    check(water.GetChunkCount() == chunkCounts.X * chunkCounts.Y);
    ChunkIndices.SetNumUninitialized(water.GetChunkCount());
    for (int32 i = 0; i < water.GetChunkCount(); ++i)
    {
        const fudo::core::ColumnCoord first = fudo::core::ChunkToCell(water.GetSpace(), water.GetDepthView(i).GetCoord());
        const FIntPoint place = (FudoConversion::FromFudoColumn(first) - FirstColumn) / chunkSize;
        ChunkIndices[place.Y * chunkCounts.X + place.X] = i;
    }

    SurfaceTexture = FudoFloatTexture::Create(ColumnCounts, PF_A32B32G32R32F, TF_Bilinear, TEXT("FudoWaterSurface"));
    UpdateSurface(water);
    return true;
}

void UFudoTopWaterTextures::CreateOtherHeights(const fudo::water::Water& water)
{
    if (OtherHeightsTexture == nullptr)
    {
        OtherHeightsTexture = FudoFloatTexture::Create(ColumnCounts, PF_G32R32F, TF_Nearest, TEXT("FudoWaterOtherHeights"));
        WriteOtherHeights(water);
    }
}

void UFudoTopWaterTextures::Update(const fudo::water::Water& water)
{
    UpdateSurface(water);
    // They change only with the ground
    if (water.GetGroundRevision() != OtherHeightsRevision)
    {
        WriteOtherHeights(water);
    }
}

void UFudoTopWaterTextures::BeginDrawingLowerSurface(const fudo::water::Water& water)
{
    ++LowerSurfaceDrawerCount;
    if (LowerSurfaceDrawerCount == 1)
    {
        WriteOtherHeights(water);
    }
}

void UFudoTopWaterTextures::EndDrawingLowerSurface(const fudo::water::Water& water)
{
    check(LowerSurfaceDrawerCount > 0);
    --LowerSurfaceDrawerCount;
    if (LowerSurfaceDrawerCount == 0)
    {
        WriteOtherHeights(water);
    }
}

void UFudoTopWaterTextures::UpdateSurface(const fudo::water::Water& water)
{
    const int32 chunkSize = fudo::core::GetChunkSizeInCells(water.GetSpace());
    const FIntPoint chunkCounts = ColumnCounts / chunkSize;
    // A new texture has no values yet, also not of the chunks that have never changed (their revision is 0)
    const bool isTextureNew = SurfaceRevision == 0;
    const auto hasChanged = [&](int32 chunk) { return isTextureNew || water.GetChunkRevision(chunk) > SurfaceRevision; };

    TArray<fudo::water::WaterVelocity> velocities;
    velocities.SetNum(fudo::core::GetCellsPerChunk(water.GetSpace()));
    for (int32 y = 0; y < chunkCounts.Y; ++y)
    {
        // One rectangle for each row of chunks, from the first to the last one that changed: writing many small ones is slow
        const TConstArrayView<int32> row = MakeConstArrayView(ChunkIndices).Slice(y * chunkCounts.X, chunkCounts.X);
        const int32 first = row.IndexOfByPredicate(hasChanged);
        if (first == INDEX_NONE)
        {
            continue;
        }
        const int32 last = row.FindLastByPredicate(hasChanged);

        const FIntPoint firstPixel = FIntPoint(first, y) * chunkSize;
        const int32 width = (last - first + 1) * chunkSize;
        TArray<FLinearColor> pixels;
        pixels.SetNumUninitialized(width * chunkSize);

        for (const int32 chunk : row.Slice(first, last - first + 1))
        {
            WriteSurfacePixels(water, chunk, FirstColumn + firstPixel, width, pixels, velocities);
        }
        FudoFloatTexture::WriteRegion(*SurfaceTexture, firstPixel, width, MoveTemp(pixels));
    }
    SurfaceRevision = water.GetRevision();
}

void UFudoTopWaterTextures::WriteSurfacePixels(const fudo::water::Water& water, int32 chunk, const FIntPoint& firstColumn, int32 width,
    TArrayView<FLinearColor> pixels, TArrayView<fudo::water::WaterVelocity> velocities)
{
    const fudo::core::ColumnSpace space = water.GetSpace();
    const fudo::core::ChunkView<float, fudo::core::ColumnSpace> depths = water.GetDepthView(chunk);
    const fudo::core::ChunkView<float, fudo::core::ColumnSpace> groundHeights = water.GetGroundHeightView(chunk);
    const fudo::core::ColumnCoord firstColumnOfChunk = fudo::core::ChunkToCell(space, depths.GetCoord());

    water.GetVelocities(chunk, FudoConversion::ToFudoSpan(velocities));

    for (int32 columnIndex = 0; columnIndex < velocities.Num(); ++columnIndex)
    {
        const fudo::core::ColumnCoord column = firstColumnOfChunk + fudo::core::IndexToLocal(space, columnIndex);
        const float depth = depths.GetAt(columnIndex);
        // Added in double: on high ground, a small depth added in float would be rounded away
        const double level = static_cast<double>(groundHeights.GetAt(columnIndex)) + static_cast<double>(depth);
        const int32 pixelIndex = FudoFloatTexture::GetPixelIndex(FudoConversion::FromFudoColumn(column) - firstColumn, width);
        pixels[pixelIndex] = FudoWaterMaterial::MakeSurfacePixel(level, depth, velocities[columnIndex]);
    }
}

void UFudoTopWaterTextures::WriteOtherHeights(const fudo::water::Water& water)
{
    if (OtherHeightsTexture == nullptr)
    {
        return;
    }
    const fudo::core::ColumnSpace space = water.GetSpace();

    TArray<FVector2f> pixels;
    pixels.Init(FudoWaterMaterial::MakeHeights(fudo::water::HeightRange{}), ColumnCounts.X * ColumnCounts.Y);

    TArray<fudo::water::HeightRange> heights;
    heights.SetNum(fudo::core::GetCellsPerChunk(space));

    // Without anything that draws the lower surfaces, the one on top of the ground goes on up to the entrances
    const int32 chunkCount = LowerSurfaceDrawerCount > 0 ? water.GetChunkCount() : 0;
    for (int32 i = 0; i < chunkCount; ++i)
    {
        if (!water.GetLowerSurfaceHeights(i, FudoConversion::ToFudoSpan(MakeArrayView(heights))))
        {
            continue;
        }
        const fudo::core::ColumnCoord firstColumnOfChunk = fudo::core::ChunkToCell(space, water.GetDepthView(i).GetCoord());
        for (int32 columnIndex = 0; columnIndex < heights.Num(); ++columnIndex)
        {
            const fudo::core::ColumnCoord column = firstColumnOfChunk + fudo::core::IndexToLocal(space, columnIndex);
            const int32 pixelIndex = FudoFloatTexture::GetPixelIndex(FudoConversion::FromFudoColumn(column) - FirstColumn, ColumnCounts.X);
            pixels[pixelIndex] = FudoWaterMaterial::MakeHeights(heights[columnIndex]);
        }
    }
    OtherHeightsRevision = water.GetGroundRevision();
    FudoFloatTexture::WriteRows(*OtherHeightsTexture, MoveTemp(pixels));
}
