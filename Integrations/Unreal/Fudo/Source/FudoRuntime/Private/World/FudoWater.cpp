// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWater.h"

#include <optional>

#include "FudoConversion.h"
#include "FudoLog.h"
#include "Profiling/FudoProfiler.h"
#include "World/FudoLowerWaterTextures.h"
#include "World/FudoTopWaterTextures.h"

#include "fudo/core/base/Profiler.h"
#include "fudo/core/base/Result.h"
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
    return FudoWorld && FudoWorld->GetWater()->IsUnderwater(FudoConversion::ToFudo(Location));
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
    if (FudoWorld == nullptr)
    {
        return nullptr;
    }
    if (TopTextures == nullptr)
    {
        UFudoTopWaterTextures* textures = NewObject<UFudoTopWaterTextures>(this);
        if (textures->SetUp(*FudoWorld->GetWater(), FirstColumn, ColumnCounts))
        {
            TopTextures = textures;
        }
    }
    return TopTextures ? TopTextures->GetSurfaceTexture() : nullptr;
}

UTexture2D* UFudoWater::GetOtherHeightsTexture()
{
    // The same columns as the surface texture, which checks that they fit in a texture
    if (GetSurfaceTexture() == nullptr)
    {
        return nullptr;
    }
    TopTextures->CreateOtherHeights(*FudoWorld->GetWater());
    return TopTextures->GetOtherHeightsTexture();
}

void UFudoWater::SetLowerSurfaceDrawn(bool isDrawn)
{
    if (GetSurfaceTexture() != nullptr)
    {
        TopTextures->SetLowerSurfaceDrawn(*FudoWorld->GetWater(), isDrawn);
    }
}

UFudoLowerWaterTextures* UFudoWater::GetLowerTextures()
{
    // The same columns as the surface texture, which checks that they fit in a texture
    if (GetSurfaceTexture() == nullptr)
    {
        return nullptr;
    }

    if (LowerTextures == nullptr)
    {
        UFudoLowerWaterTextures* textures = NewObject<UFudoLowerWaterTextures>(this);
        if (textures->SetUp(*FudoWorld->GetWater(), FirstColumn, TopTextures->GetColumnCounts()))
        {
            LowerTextures = textures;
        }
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
    // The world creates every chunk of the area, which has at least one
    const fudo::water::Water& water = *world.GetWater();
    check(water.GetChunkCount() > 0);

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
    const FInt64Point chunkCounts = FInt64Point(lastChunk) - FInt64Point(firstChunk) + FInt64Point(1, 1);
    ColumnCounts = chunkCounts * chunkSize;

    const double columnSize = FudoConversion::FromFudoLength(space.CellSize);
    const FVector2D min = FVector2D(FirstColumn) * columnSize;
    const FVector2D size = FVector2D(ColumnCounts) * columnSize;
    SurfaceBounds = FBox2D(min, min + size);
}

void UFudoWater::Disconnect()
{
    FudoWorld = nullptr;
    TopTextures = nullptr;
    LowerTextures = nullptr;
}

void UFudoWater::Update()
{
    if (FudoWorld == nullptr)
    {
        return;
    }
    RemoveGonePlacements();

    const fudo::water::Water& water = *FudoWorld->GetWater();
    const fudo::core::ProfileScope scope(FudoProfiler::Get(), "Fudo Water Textures");
    if (TopTextures != nullptr)
    {
        TopTextures->Update(water);
    }
    if (LowerTextures != nullptr)
    {
        LowerTextures->Update(water);
    }
}

void UFudoWater::RemoveGonePlacements()
{
    Sources.RemoveGone(*FudoWorld, &EnqueueRemoveSource);
    Drains.RemoveGone(*FudoWorld, &EnqueueRemoveDrain);
}
