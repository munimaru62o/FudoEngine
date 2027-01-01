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
#include "fudo/water/Waterfall.h"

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

void UFudoWater::FindWaterfalls(double MinDrop, TArray<FFudoWaterfall>& OutWaterfalls) const
{
    OutWaterfalls.Reset();
    if (FudoWorld == nullptr)
    {
        return;
    }
    const fudo::water::Water& water = *FudoWorld->GetWater();
    const fudo::core::ColumnSpace space = water.GetSpace();
    const double width = FudoConversion::FromFudoLength(space.CellSize);
    const float minDrop = static_cast<float>(FudoConversion::ToFudoLength(MinDrop));
    const auto add = [&](const fudo::water::Waterfall& waterfall) {
        FFudoWaterfall& added = OutWaterfalls.AddDefaulted_GetRef();
        added.Location = FudoConversion::FromFudo(fudo::water::GetEdgeCenter(space, waterfall));
        added.Direction = FVector::ZeroVector;
        added.Direction[waterfall.Direction.Axis] = waterfall.Direction.Delta;
        added.Width = width;
        added.Depth = FudoConversion::FromFudoLength(waterfall.Depth);
        added.LowerLevel = FudoConversion::FromFudoLength(waterfall.LowerLevel);
        added.Speed = FudoConversion::FromFudoLength(waterfall.Speed);
        added.CubicMetersPerSecond = waterfall.Flow;
    };
    for (int32 i = 0; i < water.GetChunkCount(); ++i)
    {
        water.ForEachWaterfall(i, minDrop, add);
    }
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

void UFudoWater::BeginDrawingLowerSurface()
{
    if (GetSurfaceTexture() != nullptr)
    {
        TopTextures->BeginDrawingLowerSurface(*FudoWorld->GetWater());
    }
}

void UFudoWater::EndDrawingLowerSurface()
{
    // Null after the world ended
    if (TopTextures != nullptr)
    {
        TopTextures->EndDrawingLowerSurface(*FudoWorld->GetWater());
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

void UFudoWater::Connect(fudo::world::World& world, const fudo::world::WaterAreaDesc& area)
{
    check(world.GetWater() != nullptr);
    FudoWorld = &world;

    // --- The area of the water ---
    const fudo::core::ColumnSpace space = world.GetWater()->GetSpace();
    FirstColumn = FudoConversion::FromFudoColumn(fudo::core::ChunkToCell(space, area.MinChunk));
    // In int64 and double: the far edge of a chunk at the end of the coordinates is one past int32
    const FInt64Point firstChunk(area.MinChunk.X, area.MinChunk.Y);
    const FInt64Point lastChunk(area.MaxChunk.X, area.MaxChunk.Y);
    const FInt64Point chunkCounts = lastChunk - firstChunk + FInt64Point(1, 1);
    ColumnCounts = chunkCounts * fudo::core::GetChunkSizeInCells(space);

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
