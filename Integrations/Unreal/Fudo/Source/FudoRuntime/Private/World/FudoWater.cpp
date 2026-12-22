// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWater.h"

#include <algorithm>
#include <optional>
#include <span>

#include "Engine/Texture2D.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "RenderUtils.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/water/WaterCommand.h"

bool UFudoWater::EnqueueAdd(const FVector& Location, float CubicMeters)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueAdd: the Fudo world of this water has ended"));
        return false;
    }
    const fudo::sim::AddWaterCommand command{ FudoConversion::ToFudo(Location), CubicMeters };
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        LogFudoError(TEXT("EnqueueAdd"), result.GetError());
        return false;
    }
    return true;
}

int32 UFudoWater::AddSource(UObject* Owner, const FBox& Box, float CubicMetersPerSecond)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("AddSource: the Fudo world of this water has ended"));
        return 0;
    }
    const int32 id = SourceOwners.Add(TEXT("AddSource"), Owner, Box);
    if (id == 0)
    {
        return 0;
    }
    const fudo::sim::SetWaterSourceCommand command{
        static_cast<uint32_t>(id),
        FudoConversion::ToFudo(Box.Min),
        FudoConversion::ToFudo(Box.Max),
        CubicMetersPerSecond,
    };
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        SourceOwners.Remove(id);
        LogFudoError(TEXT("AddSource"), result.GetError());
        return 0;
    }
    return id;
}

bool UFudoWater::RemoveSource(int32 SourceId)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("RemoveSource: the Fudo world of this water has ended"));
        return false;
    }
    if (!SourceOwners.Remove(SourceId))
    {
        UE_LOG(LogFudo, Warning, TEXT("RemoveSource: %d is not a source that is placed"), SourceId);
        return false;
    }
    // Removing never fails
    verify(!FudoWorld->Enqueue(fudo::sim::RemoveWaterSourceCommand{ static_cast<uint32_t>(SourceId) }).HasError());
    return true;
}

int32 UFudoWater::AddDrain(UObject* Owner, const FBox& Box)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("AddDrain: the Fudo world of this water has ended"));
        return 0;
    }
    const int32 id = DrainOwners.Add(TEXT("AddDrain"), Owner, Box);
    if (id == 0)
    {
        return 0;
    }
    const fudo::sim::SetWaterDrainCommand command{ static_cast<uint32_t>(id), FudoConversion::ToFudo(Box.Min), FudoConversion::ToFudo(Box.Max) };
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        DrainOwners.Remove(id);
        LogFudoError(TEXT("AddDrain"), result.GetError());
        return 0;
    }
    return id;
}

bool UFudoWater::RemoveDrain(int32 DrainId)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("RemoveDrain: the Fudo world of this water has ended"));
        return false;
    }
    if (!DrainOwners.Remove(DrainId))
    {
        UE_LOG(LogFudo, Warning, TEXT("RemoveDrain: %d is not a drain that is placed"), DrainId);
        return false;
    }
    // Removing never fails
    verify(!FudoWorld->Enqueue(fudo::sim::RemoveWaterDrainCommand{ static_cast<uint32_t>(DrainId) }).HasError());
    return true;
}

bool UFudoWater::IsInArea(const FVector& Location) const
{
    if (FudoWorld == nullptr)
    {
        return false;
    }
    const fudo::sim::Water& water = *FudoWorld->GetWater();
    const fudo::core::Result<fudo::core::ColumnCoord> column = fudo::core::TryWorldToCell(water.GetSpace(), FudoConversion::ToFudo(Location));
    return column.HasValue() && water.TryGetGroundHeight(*column) != nullptr;
}

double UFudoWater::GetDepth(const FVector& Location) const
{
    if (FudoWorld == nullptr)
    {
        return 0.0;
    }
    const fudo::sim::Water& water = *FudoWorld->GetWater();
    const fudo::core::Result<fudo::core::ColumnCoord> column = fudo::core::TryWorldToCell(water.GetSpace(), FudoConversion::ToFudo(Location));
    return column.HasValue() ? FudoConversion::FromFudoLength(water.GetDepth(*column)) : 0.0;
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
    const std::optional<fudo::sim::WaterSurface> surface = FudoWorld->GetWater()->FindSurface(FudoConversion::ToFudo(Location));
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

    SurfaceTexture = UTexture2D::CreateTransient(
        static_cast<int32>(ColumnCounts.X), static_cast<int32>(ColumnCounts.Y), PF_A32B32G32R32F, TEXT("FudoWaterSurface"));
    SurfaceTexture->SRGB = false;
    // Values, not colors: a material samples it as linear colors without any decoding
    SurfaceTexture->CompressionSettings = TC_HDR;
    SurfaceTexture->Filter = TF_Bilinear;
    SurfaceTexture->AddressX = TA_Clamp;
    SurfaceTexture->AddressY = TA_Clamp;
    SurfaceTexture->NeverStream = true;
    SurfaceTexture->UpdateResource();
    UpdateSurfaceTexture();
    return SurfaceTexture;
}

float UFudoWater::GetFullyWetDepth()
{
    return static_cast<float>(FudoConversion::FromFudoLength(fudo::sim::FullyWetDepth));
}

void UFudoWater::Connect(fudo::world::World& world)
{
    check(world.GetWater() != nullptr);
    FudoWorld = &world;

    // --- The area of the water: the box around its chunks ---
    const fudo::sim::Water& water = *world.GetWater();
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
    UpdateSurfaceTexture();
}

void UFudoWater::RemoveGonePlacements()
{
    if (FudoWorld == nullptr)
    {
        return;
    }
    // Removing never fails
    SourceOwners.RemoveGone(
        [this](int32 id) { verify(!FudoWorld->Enqueue(fudo::sim::RemoveWaterSourceCommand{ static_cast<uint32_t>(id) }).HasError()); });
    DrainOwners.RemoveGone(
        [this](int32 id) { verify(!FudoWorld->Enqueue(fudo::sim::RemoveWaterDrainCommand{ static_cast<uint32_t>(id) }).HasError()); });
}

void UFudoWater::UpdateSurfaceTexture()
{
    if (SurfaceTexture == nullptr || FudoWorld == nullptr)
    {
        return;
    }
    const fudo::sim::Water& water = *FudoWorld->GetWater();
    const fudo::core::ColumnSpace space = water.GetSpace();
    const int32 columnsPerChunk = fudo::core::GetCellsPerChunk(space);
    // The texture exists, so GetSurfaceTexture has checked that the size fits in int32
    const int32 width = static_cast<int32>(ColumnCounts.X);
    const int32 height = static_cast<int32>(ColumnCounts.Y);

    // Freed by the render thread after it copied them. Columns without a chunk stay 0 (the area is a box around the chunks)
    const int32 pixelCount = width * height;
    FLinearColor* pixels = new FLinearColor[pixelCount];
    std::fill_n(pixels, pixelCount, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));

    TArray<fudo::sim::WaterVelocity> velocities;
    velocities.SetNum(columnsPerChunk);
    for (int32 i = 0; i < water.GetChunkCount(); ++i)
    {
        const fudo::core::ChunkView<float, fudo::core::ColumnSpace> depths = water.GetDepthView(i);
        const fudo::core::ChunkView<float, fudo::core::ColumnSpace> groundHeights = water.GetGroundHeightView(i);
        water.GetVelocities(i, std::span<fudo::sim::WaterVelocity>(velocities.GetData(), static_cast<std::size_t>(velocities.Num())));
        const fudo::core::ColumnCoord firstColumnOfChunk = fudo::core::ChunkToCell(space, depths.GetCoord());
        for (int32 index = 0; index < columnsPerChunk; ++index)
        {
            const fudo::core::ColumnCoord column = firstColumnOfChunk + fudo::core::IndexToLocal(space, index);
            const float depth = depths.GetAt(index);
            // Added in double: on high ground, a small depth added in float would be rounded away
            const double level = static_cast<double>(groundHeights.GetAt(index)) + static_cast<double>(depth);
            const FVector velocity = FudoConversion::FromFudoWaterVelocity(velocities[index]);
            pixels[(column.Y - FirstColumn.Y) * width + (column.X - FirstColumn.X)] =
                FLinearColor(static_cast<float>(FudoConversion::FromFudoLength(level)),
                    static_cast<float>(FudoConversion::FromFudoLength(depth)),
                    static_cast<float>(velocity.X),
                    static_cast<float>(velocity.Y));
        }
    }

    // Kept until the render thread has copied the pixels, like the pixels
    FUpdateTextureRegion2D* region = new FUpdateTextureRegion2D(0, 0, 0, 0, width, height);
    constexpr uint32 BytesPerPixel = sizeof(FLinearColor);
    SurfaceTexture->UpdateTextureRegions(
        0, 1, region, width * BytesPerPixel, BytesPerPixel, reinterpret_cast<uint8*>(pixels), [](uint8* data, const FUpdateTextureRegion2D* regions) {
        delete[] reinterpret_cast<FLinearColor*>(data);
        delete regions;
    });
}
