// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWind.h"

#include "Engine/VolumeTexture.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "Profiling/FudoProfiler.h"
#include "RHIGlobals.h"
#include "Rendering/FudoFloatTexture.h"

#include "fudo/core/base/Profiler.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/CellBoxLayout.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/wind/Wind.h"
#include "fudo/wind/WindCommand.h"
#include "fudo/wind/WindVelocity.h"

namespace
{
void EnqueueRemoveForce(fudo::world::World& world, uint32_t id)
{
    // Removing never fails
    verify(!world.Enqueue(fudo::wind::RemoveWindForceCommand{ id }).HasError());
}
} // namespace

bool UFudoWind::EnqueueSetAmbientWind(const FVector& Velocity)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueSetAmbientWind: the Fudo world of this wind has ended"));
        return false;
    }
    const fudo::wind::SetAmbientWindCommand command{ FudoConversion::ToFudoWindVelocity(Velocity) };
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        LogFudoError(TEXT("EnqueueSetAmbientWind"), result.GetError());
        return false;
    }
    return true;
}

int32 UFudoWind::AddForce(UObject* Owner, const FBox& Box, const FVector& Velocity, float Rate)
{
    return Forces.Place(TEXT("AddForce"), FudoWorld, Owner, Box, [&](fudo::world::World& world, uint32_t id) {
        return world.Enqueue(fudo::wind::SetWindForceCommand{
            id,
            FudoConversion::ToFudo(Box.Min),
            FudoConversion::ToFudo(Box.Max),
            FudoConversion::ToFudoWindVelocity(Velocity),
            Rate,
        });
    });
}

bool UFudoWind::RemoveForce(int32 ForceId)
{
    return Forces.Remove(TEXT("RemoveForce"), FudoWorld, ForceId, &EnqueueRemoveForce);
}

FVector UFudoWind::GetAmbientWind() const
{
    return FudoWorld ? FudoConversion::FromFudoWindVelocity(FudoWorld->GetWind()->GetAmbientWind()) : FVector::ZeroVector;
}

bool UFudoWind::IsInArea(const FVector& Location) const
{
    if (FudoWorld == nullptr)
    {
        return false;
    }
    const fudo::wind::Wind& wind = *FudoWorld->GetWind();
    const fudo::core::Result<fudo::core::CellCoord> cell = fudo::core::TryWorldToCell(wind.GetSpace(), FudoConversion::ToFudo(Location));
    return cell.HasValue() && wind.GetLayout().Contains(*cell);
}

FVector UFudoWind::FindVelocity(const FVector& Location) const
{
    return FudoWorld ? FudoConversion::FromFudoWindVelocity(FudoWorld->GetWind()->FindVelocity(FudoConversion::ToFudo(Location)))
                     : FVector::ZeroVector;
}

UVolumeTexture* UFudoWind::GetVelocityTexture()
{
    if (FudoWorld == nullptr)
    {
        return nullptr;
    }
    if (VelocityTexture == nullptr)
    {
        CreateVelocityTexture();
    }
    return VelocityTexture;
}

void UFudoWind::Connect(fudo::world::World& world)
{
    check(world.GetWind() != nullptr);
    FudoWorld = &world;

    const fudo::wind::Wind& wind = *world.GetWind();
    const fudo::core::CellBoxLayout layout = wind.GetLayout();
    const FVector first(FudoConversion::FromFudoCell(layout.GetCells().Min));
    const FVector cellCounts(FudoConversion::FromFudoCell(layout.GetSizes()));
    const double cellSize = FudoConversion::FromFudoLength(wind.GetSpace().CellSize);
    VelocityBounds = FBox(first * cellSize, (first + cellCounts) * cellSize);
}

void UFudoWind::Disconnect()
{
    FudoWorld = nullptr;
    VelocityTexture = nullptr;
}

void UFudoWind::Update()
{
    if (FudoWorld == nullptr)
    {
        return;
    }
    Forces.RemoveGone(*FudoWorld, &EnqueueRemoveForce);

    // The wind is calculated only every few steps of the world, and the texture changes only then
    if (VelocityTexture != nullptr && FudoWorld->GetWind()->GetRevision() != TextureRevision)
    {
        WriteVelocityTexture();
    }
}

void UFudoWind::CreateVelocityTexture()
{
    const FIntVector cellCounts = FudoConversion::FromFudoCell(FudoWorld->GetWind()->GetLayout().GetSizes());
    const int32 maxSize = static_cast<int32>(GMaxVolumeTextureDimensions);
    if (cellCounts.GetMax() > maxSize)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("The wind has no texture: it has %d x %d x %d cells, more than a volume texture can have (%d)"),
            cellCounts.X,
            cellCounts.Y,
            cellCounts.Z,
            maxSize);
        return;
    }
    VelocityTexture = FudoFloatTexture::CreateVolume(cellCounts, PF_A32B32G32R32F, TF_Bilinear, TEXT("FudoWindVelocity"));
    WriteVelocityTexture();
}

void UFudoWind::WriteVelocityTexture()
{
    const fudo::core::ProfileScope scope(FudoProfiler::Get(), "Fudo Wind Texture");
    const fudo::wind::Wind& wind = *FudoWorld->GetWind();
    TArray<fudo::wind::WindVelocity> velocities;
    velocities.SetNum(wind.GetLayout().GetCellCount());
    wind.GetVelocities(FudoConversion::ToFudoSpan(MakeArrayView(velocities)));

    // Both go along X, Y and Z in the same order
    TArray<FLinearColor> texels;
    texels.Reserve(velocities.Num());
    for (const fudo::wind::WindVelocity& windVelocity : velocities)
    {
        const FVector velocity = FudoConversion::FromFudoWindVelocity(windVelocity);
        texels.Emplace(static_cast<float>(velocity.X), static_cast<float>(velocity.Y), static_cast<float>(velocity.Z), 0.0f);
    }
    FudoFloatTexture::WriteVolume(*VelocityTexture, MoveTemp(texels));
    TextureRevision = wind.GetRevision();
}
