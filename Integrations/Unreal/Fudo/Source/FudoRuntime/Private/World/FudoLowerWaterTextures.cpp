// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoLowerWaterTextures.h"

#include "Engine/Texture2D.h"
#include "RenderUtils.h"

#include <algorithm>
#include <span>

#include "FudoConversion.h"
#include "FudoLog.h"
#include "Rendering/FudoFloatTexture.h"
#include "Rendering/FudoWaterMaterial.h"

#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/LowerWaterSurfaceColumn.h"
#include "fudo/water/Water.h"
#include "fudo/water/WaterLayer.h"

namespace
{
/** The tiles in a row of the textures, if they are not too large for that many. */
constexpr int32 PreferredTilesPerRow = 16;

/**
 * The most surfaces that the textures have. About as many as can be found in real time: 1000 take almost a whole step of 1/30 s.
 * A level that needs more most likely has far more wet passages than intended.
 */
constexpr int32 MaxTiles = 1024;

/** The pixels texture has the numbers of pixels as floats, which are exact up to this. */
constexpr int32 MaxPixels = 1 << 24;

/** Marks no pixel and no ceiling in the pixels texture. FudoWaterColumns.ush uses the same. */
constexpr float NoPixel = -1.0f;
constexpr float NoCeiling = -1.0e30f;

/** Whether any place in a column gets its water from a surface, from its pixel of the heights texture (see UFudoLowerWaterTextures::GetHeightsTexture). */
bool HasPlaces(const FLinearColor& heights)
{
    return heights.B <= heights.A;
}
} // namespace

UTexture2D* UFudoLowerWaterTextures::GetPixelsTexture()
{
    if (PixelsTexture == nullptr)
    {
        PixelsTexture = FudoFloatTexture::Create(ColumnCounts, PF_A32B32G32R32F, TF_Nearest, TEXT("FudoWaterLowerPixels"));
        WritePixelsTexture();
    }
    return PixelsTexture;
}

FBox2D UFudoLowerWaterTextures::GetTileBounds(int32 tile) const
{
    const FVector2D min = FVector2D(GetFirstColumn(*Tiles[tile].Surface) - GetFirstPixel(tile)) * ColumnSize;
    return FBox2D(min, min + FVector2D(SurfaceTexture->GetSizeX(), SurfaceTexture->GetSizeY()) * ColumnSize);
}

bool UFudoLowerWaterTextures::SetUp(const fudo::water::Water& water, const FIntPoint& firstColumn, const FIntPoint& columnCounts)
{
    const fudo::core::ColumnSpace space = water.GetSpace();
    const int32 maxTextureSize = static_cast<int32>(GetMax2DTextureDimension());
    FirstColumn = firstColumn;
    ColumnCounts = columnCounts;
    ChunkColumns = fudo::core::GetChunkSizeInCells(space);
    TileColumns = fudo::water::GetLowerWaterSurfaceSize(space);
    ColumnSize = FudoConversion::FromFudoLength(space.CellSize);
    TilesPerRow = FMath::Min(PreferredTilesPerRow, maxTextureSize / TileColumns);
    if (TilesPerRow == 0)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("The water under the ground has no textures: a chunk of the water has %d columns along a side, more than a texture can have (%d)"),
            ChunkColumns,
            maxTextureSize);
        return false;
    }
    const int32 pixelsPerRow = TilesPerRow * TileColumns * TileColumns;
    MaxTileRows = FMath::Min3(FMath::DivideAndRoundUp(MaxTiles, TilesPerRow), maxTextureSize / TileColumns, MaxPixels / pixelsPerRow);
    if (MaxTileRows == 0)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("The water under the ground has no textures: a chunk of the water has %d columns along a side, more than they can have"),
            ChunkColumns);
        return false;
    }

    // Also without any water under the ground, so what reads the textures always gets some
    SurfacePixels.SetNumZeroed(pixelsPerRow);
    HeightsPixels.SetNumZeroed(pixelsPerRow);
    UpdateCeilings(water);
    WriteTextures();
    Update(water);
    return true;
}

void UFudoLowerWaterTextures::Update(const fudo::water::Water& water)
{
    // --- The surfaces that have changed ---
    HavePlacesChanged = false;
    bool haveTilesChanged = false;
    for (int32 i = 0; i < water.GetChunkCount(); ++i)
    {
        if (water.GetLowerSurfaceRevision(i) <= SurfacesRevision)
        {
            continue;
        }
        const fudo::core::ColumnChunkCoord chunk = water.GetDepthView(i).GetCoord();
        int32 number = 0;
        water.ForEachLowerSurface(i, [&](std::span<const fudo::water::LowerWaterSurfaceColumn> columns) {
            if (const int32 index = FindOrAddTile(FIntVector(chunk.X, chunk.Y, number)); index != INDEX_NONE)
            {
                WriteTile(index, columns);
                haveTilesChanged = true;
            }
            ++number;
        });
        RemoveTilesFrom(FIntVector(chunk.X, chunk.Y, number));
    }
    SurfacesRevision = water.GetRevision();

    // --- The textures ---
    if (haveTilesChanged)
    {
        WriteTextures();
    }
    const bool hasGroundChanged = water.GetGroundRevision() != CeilingsRevision;
    if (hasGroundChanged)
    {
        UpdateCeilings(water);
    }
    // Not at each step: it has every column of the area
    if (HavePlacesChanged || hasGroundChanged)
    {
        WritePixelsTexture();
    }
}

int32 UFudoLowerWaterTextures::FindOrAddTile(const FIntVector& surface)
{
    if (const int32* found = TilesBySurface.Find(surface); found != nullptr)
    {
        return *found;
    }
    int32 index = Tiles.IndexOfByPredicate([](const FFudoLowerWaterTile& tile) { return !tile.Surface.IsSet(); });
    if (index == INDEX_NONE)
    {
        if (Tiles.Num() >= TilesPerRow * MaxTileRows)
        {
            if (!HasReportedFull)
            {
                HasReportedFull = true;
                // Not check(): it depends on the level and on what is dug in it, and the game can go on
                ensureAlwaysMsgf(false,
                    TEXT("More than %d surfaces of water under the ground. The others are not drawn, and can leave holes at their entrances"),
                    Tiles.Num());
            }
            return INDEX_NONE;
        }
        index = Tiles.AddDefaulted();
        // A row of tiles more in the pixels, if this one is the first in it
        const int32 rowCount = FMath::DivideAndRoundUp(Tiles.Num(), TilesPerRow);
        const int32 pixelCount = rowCount * TilesPerRow * TileColumns * TileColumns;
        SurfacePixels.SetNumZeroed(pixelCount);
        HeightsPixels.SetNumZeroed(pixelCount);
    }
    Tiles[index].Surface = surface;
    TilesBySurface.Add(surface, index);
    HavePlacesChanged = true;
    return index;
}

void UFudoLowerWaterTextures::RemoveTilesFrom(FIntVector surface)
{
    // The surfaces of a chunk that have a tile are always the first ones, also after there was no more room
    int32 index = INDEX_NONE;
    while (TilesBySurface.RemoveAndCopyValue(surface, index))
    {
        Tiles[index].Surface.Reset();
        HavePlacesChanged = true;
        ++surface.Z;
    }
}

void UFudoLowerWaterTextures::WriteTile(int32 index, std::span<const fudo::water::LowerWaterSurfaceColumn> columns)
{
    const FIntPoint firstPixel = GetFirstPixel(index);
    const int32 width = TilesPerRow * TileColumns;
    float lowest = TNumericLimits<float>::Max();
    float highest = TNumericLimits<float>::Lowest();
    for (int32 y = 0; y < TileColumns; ++y)
    {
        for (int32 x = 0; x < TileColumns; ++x)
        {
            const fudo::water::LowerWaterSurfaceColumn& column = columns[y * TileColumns + x];
            const FVector velocity = FudoConversion::FromFudoWaterVelocity(column.Velocity);
            const float level = static_cast<float>(FudoConversion::FromFudoLength(column.Level));
            const FVector2f otherHeights = FudoWaterMaterial::MakeHeights(column.OtherHeights);
            const FVector2f ownHeights = FudoWaterMaterial::MakeHeights(column.OwnHeights);
            const int32 pixel = (firstPixel.Y + y) * width + firstPixel.X + x;
            SurfacePixels[pixel] = FLinearColor(level,
                static_cast<float>(FudoConversion::FromFudoLength(column.Depth)),
                static_cast<float>(velocity.X),
                static_cast<float>(velocity.Y));
            const bool hadPlaces = HasPlaces(HeightsPixels[pixel]);
            HeightsPixels[pixel] = FLinearColor(otherHeights.X, otherHeights.Y, ownHeights.X, ownHeights.Y);
            HavePlacesChanged = HavePlacesChanged || HasPlaces(HeightsPixels[pixel]) != hadPlaces;
            if (column.Depth > 0.0f)
            {
                lowest = std::min(lowest, level);
                highest = std::max(highest, level);
            }
        }
    }
    FFudoLowerWaterTile& tile = Tiles[index];
    tile.LowestLevel = lowest;
    tile.HighestLevel = highest;
}

void UFudoLowerWaterTextures::WriteTextures()
{
    const int32 width = TilesPerRow * TileColumns;
    const int32 height = SurfacePixels.Num() / width;
    if (SurfaceTexture == nullptr || SurfaceTexture->GetSizeY() < height)
    {
        // Twice as many rows as needed, so digging a long tunnel does not make new textures again and again
        const FIntPoint size(width, FMath::Min(2 * height, MaxTileRows * TileColumns));
        SurfaceTexture = FudoFloatTexture::Create(size, PF_A32B32G32R32F, TF_Bilinear, TEXT("FudoWaterLowerSurface"));
        HeightsTexture = FudoFloatTexture::Create(size, PF_A32B32G32R32F, TF_Nearest, TEXT("FudoWaterLowerHeights"));
    }
    FudoFloatTexture::WriteRows(*SurfaceTexture, SurfacePixels);
    FudoFloatTexture::WriteRows(*HeightsTexture, HeightsPixels);
}

void UFudoLowerWaterTextures::WritePixelsTexture()
{
    if (PixelsTexture == nullptr)
    {
        return;
    }
    TArray<FLinearColor> pixels;
    pixels.Reserve(Ceilings.Num());
    for (const float ceiling : Ceilings)
    {
        pixels.Emplace(ceiling, NoPixel, NoPixel, NoPixel);
    }

    const int32 width = TilesPerRow * TileColumns;
    for (int32 index = 0; index < Tiles.Num(); ++index)
    {
        if (!Tiles[index].Surface.IsSet())
        {
            continue;
        }
        const FIntPoint firstPixel = GetFirstPixel(index);
        const FIntPoint firstPlace = GetFirstColumn(*Tiles[index].Surface) - FirstColumn;
        // Not the outermost columns, since blending also reads those next to a column.
        // The walls up to LowerWaterSurfaceWallColumns past the chunk are the furthest that have heights of their own
        for (int32 y = 1; y + 1 < TileColumns; ++y)
        {
            for (int32 x = 1; x + 1 < TileColumns; ++x)
            {
                const FIntPoint place = firstPlace + FIntPoint(x, y);
                const int32 pixel = (firstPixel.Y + y) * width + firstPixel.X + x;
                const bool isInArea = place.X >= 0 && place.Y >= 0 && place.X < ColumnCounts.X && place.Y < ColumnCounts.Y;
                if (!isInArea || !HasPlaces(HeightsPixels[pixel]))
                {
                    continue;
                }
                FLinearColor& found = pixels[place.Y * ColumnCounts.X + place.X];
                for (float* channel : { &found.G, &found.B, &found.A })
                {
                    if (*channel == NoPixel)
                    {
                        *channel = static_cast<float>(pixel);
                        break;
                    }
                }
            }
        }
    }
    FudoFloatTexture::WriteRows(*PixelsTexture, MoveTemp(pixels));
}

void UFudoLowerWaterTextures::UpdateCeilings(const fudo::water::Water& water)
{
    Ceilings.Init(NoCeiling, ColumnCounts.X * ColumnCounts.Y);
    for (int32 i = 0; i < water.GetChunkCount(); ++i)
    {
        water.ForEachLowerLayer(i, [&](const fudo::core::ColumnCoord& column, const fudo::water::WaterLayer& layer) {
            float& ceiling = Ceilings[(column.Y - FirstColumn.Y) * ColumnCounts.X + column.X - FirstColumn.X];
            ceiling = std::max(ceiling, static_cast<float>(FudoConversion::FromFudoLength(layer.Ceiling)));
        });
    }
    CeilingsRevision = water.GetGroundRevision();
}

FIntPoint UFudoLowerWaterTextures::GetFirstColumn(const FIntVector& surface) const
{
    return FIntPoint(surface.X, surface.Y) * ChunkColumns - FIntPoint(fudo::water::LowerWaterSurfaceBorder, fudo::water::LowerWaterSurfaceBorder);
}
