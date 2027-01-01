// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWind.h"

#include "Engine/VolumeTexture.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "RHICommandList.h"
#include "RHIGlobals.h"
#include "RenderingThread.h"
#include "TextureResource.h"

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
    return FudoWorld != nullptr ? FudoConversion::FromFudoWindVelocity(FudoWorld->GetWind()->GetAmbientWind()) : FVector::ZeroVector;
}

bool UFudoWind::IsInArea(const FVector& Location) const
{
    if (FudoWorld == nullptr)
    {
        return false;
    }
    const fudo::wind::Wind& wind = *FudoWorld->GetWind();
    const fudo::core::Result<fudo::core::CellCoord> cell = fudo::core::TryWorldToCell(wind.GetSpace(), FudoConversion::ToFudo(Location));
    return cell.HasValue() && wind.TryGetSolidShare(*cell) != nullptr;
}

FVector UFudoWind::FindVelocity(const FVector& Location) const
{
    return FudoWorld != nullptr ? FudoConversion::FromFudoWindVelocity(FudoWorld->GetWind()->FindVelocity(FudoConversion::ToFudo(Location)))
                                : FVector::ZeroVector;
}

UVolumeTexture* UFudoWind::GetVelocityTexture()
{
    if (VelocityTexture != nullptr || FudoWorld == nullptr)
    {
        return VelocityTexture;
    }
    const int32 maxSize = static_cast<int32>(GMaxVolumeTextureDimensions);
    if (CellCounts.GetMax() > maxSize)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("GetVelocityTexture: the wind has %d x %d x %d cells, more than a volume texture can have (%d)"),
            CellCounts.X,
            CellCounts.Y,
            CellCounts.Z,
            maxSize);
        return nullptr;
    }

    VelocityTexture = UVolumeTexture::CreateTransient(CellCounts.X, CellCounts.Y, CellCounts.Z, PF_A32B32G32R32F, TEXT("FudoWindVelocity"));
    VelocityTexture->SRGB = false;
    // Values, not colors: a shader samples it as linear colors without any decoding
    VelocityTexture->CompressionSettings = TC_HDR;
    VelocityTexture->Filter = TF_Bilinear;
    VelocityTexture->AddressMode = TA_Clamp;
    VelocityTexture->NeverStream = true;
    VelocityTexture->UpdateResource();
    WriteVelocityTexture();
    return VelocityTexture;
}

void UFudoWind::Connect(fudo::world::World& world)
{
    check(world.GetWind() != nullptr);
    FudoWorld = &world;

    const fudo::wind::Wind& wind = *world.GetWind();
    const fudo::core::CellBoxLayout layout = wind.GetLayout();
    CellCounts = FudoConversion::FromFudoCell(layout.GetSizes());
    const double cellSize = FudoConversion::FromFudoLength(wind.GetSpace().CellSize);
    const FVector first(FudoConversion::FromFudoCell(layout.GetCells().Min));
    VelocityBounds = FBox(first * cellSize, (first + FVector(CellCounts)) * cellSize);
}

void UFudoWind::Disconnect()
{
    FudoWorld = nullptr;
}

void UFudoWind::Update()
{
    if (FudoWorld != nullptr)
    {
        Forces.RemoveGone(*FudoWorld, &EnqueueRemoveForce);
    }
    // The wind is calculated only every few steps of the world, and the texture changes only then
    if (VelocityTexture != nullptr && FudoWorld != nullptr && FudoWorld->GetWind()->GetRevision() != TextureRevision)
    {
        WriteVelocityTexture();
    }
}

void UFudoWind::WriteVelocityTexture()
{
    check(VelocityTexture != nullptr && FudoWorld != nullptr);
    const fudo::wind::Wind& wind = *FudoWorld->GetWind();
    TextureRevision = wind.GetRevision();
    FTextureResource* resource = VelocityTexture->GetResource();
    if (resource == nullptr)
    {
        return;
    }

    // Both go along X, Y and Z in the same order
    TArray<fudo::wind::WindVelocity> velocities;
    velocities.SetNum(wind.GetLayout().GetCellCount());
    wind.GetVelocities(FudoConversion::ToFudoSpan(MakeArrayView(velocities)));
    TArray<FLinearColor> texels;
    texels.Reserve(velocities.Num());
    for (const fudo::wind::WindVelocity& windVelocity : velocities)
    {
        const FVector velocity = FudoConversion::FromFudoWindVelocity(windVelocity);
        texels.Emplace(static_cast<float>(velocity.X), static_cast<float>(velocity.Y), static_cast<float>(velocity.Z), 0.0f);
    }

    // The render thread releases the resource only after the commands queued before, so it is still there when this runs
    ENQUEUE_RENDER_COMMAND(FudoUpdateWindVelocityTexture)
    ([resource, texels = MoveTemp(texels), counts = CellCounts](FRHICommandListImmediate& rhiCommandList) {
        FRHITexture* texture = resource->GetTextureRHI();
        if (texture == nullptr)
        {
            return;
        }
        constexpr uint32 BytesPerTexel = sizeof(FLinearColor);
        const FUpdateTextureRegion3D region(0, 0, 0, 0, 0, 0, counts.X, counts.Y, counts.Z);
        rhiCommandList.UpdateTexture3D(
            texture, 0, region, counts.X * BytesPerTexel, counts.X * counts.Y * BytesPerTexel, reinterpret_cast<const uint8*>(texels.GetData()));
    });
}
