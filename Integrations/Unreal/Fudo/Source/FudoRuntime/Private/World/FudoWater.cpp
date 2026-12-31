// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWater.h"

#include <optional>
#include <span>

#include "Engine/Texture2D.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "Profiling/FudoProfiler.h"
#include "RenderUtils.h"
#include "Rendering/FudoFloatTexture.h"
#include "Rendering/FudoWaterMaterial.h"
#include "World/FudoLowerWaterTextures.h"

#include "fudo/core/base/Profiler.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/Water.h"
#include "fudo/water/WaterCommand.h"
#include "fudo/water/WaterLayer.h"

namespace
{
// Removing never fails

void EnqueueRemoveSource(fudo::world::World& world, uint32_t id)
{
    verify(!world.Enqueue(fudo::water::RemoveWaterSourceCommand{ id }).HasError());
}

void EnqueueRemoveDrain(fudo::world::World& world, uint32_t id)
{
    verify(!world.Enqueue(fudo::water::RemoveWaterDrainCommand{ id }).HasError());
}
} // namespace

bool UFudoWater::EnqueueAdd(const FVector& Location, float CubicMeters)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueAdd: the Fudo world of this water has ended"));
        return false;
    }
    const fudo::water::AddWaterCommand command{ FudoConversion::ToFudo(Location), CubicMeters };
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        LogFudoError(TEXT("EnqueueAdd"), result.GetError());
        return false;
    }
    return true;
}

int32 UFudoWater::AddSource(UObject* Owner, const FBox& Box, float CubicMetersPerSecond)
{
    return Sources.Place(TEXT("AddSource"), FudoWorld, Owner, Box, [&](fudo::world::World& world, uint32_t id) {
        return world.Enqueue(
            fudo::water::SetWaterSourceCommand{ id, FudoConversion::ToFudo(Box.Min), FudoConversion::ToFudo(Box.Max), CubicMetersPerSecond });
    });
}

bool UFudoWater::RemoveSource(int32 SourceId)
{
    return Sources.Remove(TEXT("RemoveSource"), FudoWorld, SourceId, &EnqueueRemoveSource);
}

int32 UFudoWater::AddDrain(UObject* Owner, const FBox& Box)
{
    return Drains.Place(TEXT("AddDrain"), FudoWorld, Owner, Box, [&](fudo::world::World& world, uint32_t id) {
        return world.Enqueue(fudo::water::SetWaterDrainCommand{ id, FudoConversion::ToFudo(Box.Min), FudoConversion::ToFudo(Box.Max) });
    });
}

bool UFudoWater::RemoveDrain(int32 DrainId)
{
    return Drains.Remove(TEXT("RemoveDrain"), FudoWorld, DrainId, &EnqueueRemoveDrain);
}

bool UFudoWater::IsInArea(const FVector& Location) const
{
    if (FudoWorld == nullptr)
    {
        return false;
    }
    const fudo::water::Water& water = *FudoWorld->GetWater();
    const fudo::core::Result<fudo::core::ColumnCoord> column = fudo::core::TryWorldToCell(water.GetSpace(), FudoConversion::ToFudo(Location));
    return column.HasValue() && water.TryGetGroundHeight(*column) != nullptr;
}

double UFudoWater::GetDepth(const FVector& Location) const
{
    if (FudoWorld == nullptr)
    {
        return 0.0;
    }
    const std::optional<fudo::water::WaterLayer> layer = FudoWorld->GetWater()->FindLayer(FudoConversion::ToFudo(Location));
    return layer.has_value() ? FudoConversion::FromFudoLength(layer->Depth) : 0.0;
}

bool UFudoWater::IsUnderwater(const FVector& Location) const
{
    return FudoWorld != nullptr && FudoWorld->GetWater()->IsUnderwater(FudoConversion::ToFudo(Location));
}

bool UFudoWater::FindSurface(const FVector& Location, FFudoWaterSurface& OutSurface) const
{
    if (FudoWorld == nullptr)
    {
        return false;
    }
    const std::optional<fudo::water::WaterSurface> surface = FudoWorld->GetWater()->FindSurface(FudoConversion::ToFudo(Location));
    if (!surface.has_value())
    {
        return false;
    }
    OutSurface.Level = FudoConversion::FromFudoLength(surface->Level);
    OutSurface.Depth = FudoConversion::FromFudoLength(surface->Depth);
    OutSurface.Velocity = FudoConversion::FromFudoWaterVelocity(surface->Velocity);
    return true;
}

UTexture2D* UFudoWater::GetSurfaceTexture()
{
    if (SurfaceTexture != nullptr || FudoWorld == nullptr)
    {
        return SurfaceTexture;
    }
    const int32 maxSize = static_cast<int32>(GetMax2DTextureDimension());
    if (ColumnCounts.X > maxSize || ColumnCounts.Y > maxSize)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("GetSurfaceTexture: the water has %lld x %lld columns, more than a texture can have (%d)"),
            ColumnCounts.X,
            ColumnCounts.Y,
            maxSize);
        return nullptr;
    }

    SurfaceTexture = FudoFloatTexture::Create(
        FIntPoint(static_cast<int32>(ColumnCounts.X), static_cast<int32>(ColumnCounts.Y)), PF_A32B32G32R32F, TF_Bilinear, TEXT("FudoWaterSurface"));

    const fudo::water::Water& water = *FudoWorld->GetWater();
    const int32 chunkSize = fudo::core::GetChunkSizeInCells(water.GetSpace());
    const FIntPoint chunkCounts = FIntPoint(SurfaceTexture->GetSizeX(), SurfaceTexture->GetSizeY()) / chunkSize;
    ChunkIndices.Init(INDEX_NONE, chunkCounts.X * chunkCounts.Y);
    for (int32 i = 0; i < water.GetChunkCount(); ++i)
    {
        const fudo::core::ColumnCoord first = fudo::core::ChunkToCell(water.GetSpace(), water.GetDepthView(i).GetCoord());
        const FIntPoint place = (FIntPoint(first.X, first.Y) - FirstColumn) / chunkSize;
        ChunkIndices[place.Y * chunkCounts.X + place.X] = i;
    }
    UpdateSurfaceTexture();
    return SurfaceTexture;
}

UTexture2D* UFudoWater::GetOtherHeightsTexture()
{
    // The same columns as the surface texture, which checks that they fit in a texture
    const UTexture2D* surface = OtherHeightsTexture == nullptr ? GetSurfaceTexture() : nullptr;
    if (surface == nullptr || FudoWorld == nullptr)
    {
        return OtherHeightsTexture;
    }
    OtherHeightsTexture =
        FudoFloatTexture::Create(FIntPoint(surface->GetSizeX(), surface->GetSizeY()), PF_G32R32F, TF_Nearest, TEXT("FudoWaterOtherHeights"));
    WriteOtherHeightsTexture();
    return OtherHeightsTexture;
}

void UFudoWater::SetLowerSurfaceDrawn(bool isDrawn)
{
    if (IsLowerSurfaceDrawn != isDrawn)
    {
        IsLowerSurfaceDrawn = isDrawn;
        WriteOtherHeightsTexture();
    }
}

UFudoLowerWaterTextures* UFudoWater::GetLowerTextures()
{
    // The same columns as the surface texture, which checks that they fit in a texture
    if (LowerTextures != nullptr || FudoWorld == nullptr || GetSurfaceTexture() == nullptr)
    {
        return LowerTextures;
    }
    UFudoLowerWaterTextures* textures = NewObject<UFudoLowerWaterTextures>(this);
    if (textures->SetUp(*FudoWorld->GetWater(), FirstColumn, FIntPoint(SurfaceTexture->GetSizeX(), SurfaceTexture->GetSizeY())))
    {
        LowerTextures = textures;
    }
    return LowerTextures;
}

float UFudoWater::GetFullyWetDepth()
{
    return static_cast<float>(FudoConversion::FromFudoLength(fudo::water::FullyWetDepth));
}

void UFudoWater::Connect(fudo::world::World& world)
{
    check(world.GetWater() != nullptr);
    FudoWorld = &world;

    // --- The area of the water: the box around its chunks ---
    const fudo::water::Water& water = *world.GetWater();
    if (water.GetChunkCount() == 0)
    {
        return;
    }
    const fudo::core::ColumnSpace space = water.GetSpace();
    FIntPoint firstChunk(TNumericLimits<int32>::Max(), TNumericLimits<int32>::Max());
    FIntPoint lastChunk(TNumericLimits<int32>::Min(), TNumericLimits<int32>::Min());
    for (int32 i = 0; i < water.GetChunkCount(); ++i)
    {
        const fudo::core::ColumnChunkCoord chunk = water.GetDepthView(i).GetCoord();
        firstChunk = FIntPoint(FMath::Min(firstChunk.X, chunk.X), FMath::Min(firstChunk.Y, chunk.Y));
        lastChunk = FIntPoint(FMath::Max(lastChunk.X, chunk.X), FMath::Max(lastChunk.Y, chunk.Y));
    }
    const int32 chunkSize = fudo::core::GetChunkSizeInCells(space);
    const fudo::core::ColumnCoord first = fudo::core::ChunkToCell(space, fudo::core::ColumnChunkCoord{ firstChunk.X, firstChunk.Y });
    FirstColumn = FIntPoint(first.X, first.Y);
    // In int64 and double: the far edge of a chunk at the end of the coordinates is one past int32
    ColumnCounts = FInt64Point(
        (static_cast<int64>(lastChunk.X) - firstChunk.X + 1) * chunkSize, (static_cast<int64>(lastChunk.Y) - firstChunk.Y + 1) * chunkSize);
    const double columnSize = FudoConversion::FromFudoLength(space.CellSize);
    SurfaceBounds = FBox2D(FVector2D(FirstColumn) * columnSize, (FVector2D(FirstColumn) + FVector2D(ColumnCounts)) * columnSize);
}

void UFudoWater::Disconnect()
{
    FudoWorld = nullptr;
}

void UFudoWater::Update()
{
    RemoveGonePlacements();

    const fudo::core::ProfileScope scope(FudoProfiler::Get(), "Fudo Water Textures");
    UpdateSurfaceTexture();
    // They change only with the ground
    if (OtherHeightsTexture != nullptr && FudoWorld != nullptr && FudoWorld->GetWater()->GetGroundRevision() != OtherHeightsRevision)
    {
        WriteOtherHeightsTexture();
    }
    if (LowerTextures != nullptr && FudoWorld != nullptr)
    {
        LowerTextures->Update(*FudoWorld->GetWater());
    }
}

void UFudoWater::RemoveGonePlacements()
{
    if (FudoWorld == nullptr)
    {
        return;
    }
    Sources.RemoveGone(*FudoWorld, &EnqueueRemoveSource);
    Drains.RemoveGone(*FudoWorld, &EnqueueRemoveDrain);
}

void UFudoWater::UpdateSurfaceTexture()
{
    if (SurfaceTexture == nullptr || FudoWorld == nullptr)
    {
        return;
    }
    const fudo::water::Water& water = *FudoWorld->GetWater();
    const int32 chunkSize = fudo::core::GetChunkSizeInCells(water.GetSpace());
    // The texture exists, so GetSurfaceTexture has checked that the size fits in int32
    const FIntPoint chunkCounts(static_cast<int32>(ColumnCounts.X / chunkSize), static_cast<int32>(ColumnCounts.Y / chunkSize));
    // A new texture has no values yet, also not where there is no chunk
    const bool isTextureNew = SurfaceRevision == 0;

    TArray<fudo::water::WaterVelocity> velocities;
    velocities.SetNum(fudo::core::GetCellsPerChunk(water.GetSpace()));
    for (int32 y = 0; y < chunkCounts.Y; ++y)
    {
        // One rectangle for each row of chunks, from the first to the last one that changed: writing many small ones is slow
        const TConstArrayView<int32> row = MakeConstArrayView(ChunkIndices).Slice(y * chunkCounts.X, chunkCounts.X);
        const auto hasChanged = [&](int32 chunk) { return isTextureNew || (chunk != INDEX_NONE && water.GetChunkRevision(chunk) > SurfaceRevision); };
        const int32 first = row.IndexOfByPredicate(hasChanged);
        if (first == INDEX_NONE)
        {
            continue;
        }
        const int32 last = row.FindLastByPredicate(hasChanged);

        const FIntPoint firstPixel = FIntPoint(first, y) * chunkSize;
        const int32 width = (last - first + 1) * chunkSize;
        // Columns without a chunk stay 0 (the area is a box around the chunks)
        TArray<FLinearColor> pixels;
        pixels.Init(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f), width * chunkSize);
        for (const int32 chunk : row.Slice(first, last - first + 1))
        {
            if (chunk != INDEX_NONE)
            {
                WriteSurfacePixels(chunk, FirstColumn + firstPixel, width, pixels, velocities);
            }
        }
        FudoFloatTexture::WriteRegion(*SurfaceTexture, firstPixel, width, MoveTemp(pixels));
    }
    SurfaceRevision = water.GetRevision();
}

void UFudoWater::WriteSurfacePixels(
    int32 chunk, const FIntPoint& firstColumn, int32 width, TArrayView<FLinearColor> pixels, TArrayView<fudo::water::WaterVelocity> velocities) const
{
    const fudo::water::Water& water = *FudoWorld->GetWater();
    const fudo::core::ColumnSpace space = water.GetSpace();
    const fudo::core::ChunkView<float, fudo::core::ColumnSpace> depths = water.GetDepthView(chunk);
    const fudo::core::ChunkView<float, fudo::core::ColumnSpace> groundHeights = water.GetGroundHeightView(chunk);
    water.GetVelocities(chunk, std::span<fudo::water::WaterVelocity>(velocities.GetData(), static_cast<std::size_t>(velocities.Num())));
    const fudo::core::ColumnCoord firstColumnOfChunk = fudo::core::ChunkToCell(space, depths.GetCoord());
    for (int32 index = 0; index < velocities.Num(); ++index)
    {
        const fudo::core::ColumnCoord column = firstColumnOfChunk + fudo::core::IndexToLocal(space, index);
        const float depth = depths.GetAt(index);
        // Added in double: on high ground, a small depth added in float would be rounded away
        const double level = static_cast<double>(groundHeights.GetAt(index)) + static_cast<double>(depth);
        const FVector velocity = FudoConversion::FromFudoWaterVelocity(velocities[index]);
        pixels[(column.Y - firstColumn.Y) * width + (column.X - firstColumn.X)] =
            FLinearColor(static_cast<float>(FudoConversion::FromFudoLength(level)),
                static_cast<float>(FudoConversion::FromFudoLength(depth)),
                static_cast<float>(velocity.X),
                static_cast<float>(velocity.Y));
    }
}

void UFudoWater::WriteOtherHeightsTexture()
{
    if (OtherHeightsTexture == nullptr || FudoWorld == nullptr)
    {
        return;
    }
    const fudo::water::Water& water = *FudoWorld->GetWater();
    const fudo::core::ColumnSpace space = water.GetSpace();
    const int32 width = OtherHeightsTexture->GetSizeX();
    TArray<FVector2f> pixels;
    pixels.Init(FudoWaterMaterial::MakeHeights(fudo::water::WaterSurfaceHeights{}), width * OtherHeightsTexture->GetSizeY());
    TArray<fudo::water::WaterSurfaceHeights> heights;
    heights.SetNum(fudo::core::GetCellsPerChunk(space));
    // Without anything that draws the lower surfaces, the one on top of the ground goes on up to the entrances
    const int32 chunkCount = IsLowerSurfaceDrawn ? water.GetChunkCount() : 0;
    for (int32 i = 0; i < chunkCount; ++i)
    {
        if (!water.GetLowerSurfaceHeights(i, std::span<fudo::water::WaterSurfaceHeights>(heights.GetData(), static_cast<std::size_t>(heights.Num()))))
        {
            continue;
        }
        const fudo::core::ColumnCoord firstColumnOfChunk = fudo::core::ChunkToCell(space, water.GetDepthView(i).GetCoord());
        for (int32 index = 0; index < heights.Num(); ++index)
        {
            const fudo::core::ColumnCoord column = firstColumnOfChunk + fudo::core::IndexToLocal(space, index);
            pixels[(column.Y - FirstColumn.Y) * width + (column.X - FirstColumn.X)] = FudoWaterMaterial::MakeHeights(heights[index]);
        }
    }
    OtherHeightsRevision = water.GetGroundRevision();
    FudoFloatTexture::WriteRows(*OtherHeightsTexture, MoveTemp(pixels));
}
