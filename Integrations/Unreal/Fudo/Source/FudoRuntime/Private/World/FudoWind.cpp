// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWind.h"

#include "Engine/VolumeTexture.h"
#include "FudoLog.h"
#include "Grid/FudoConversion.h"
#include "RHICommandList.h"
#include "RHIGlobals.h"
#include "RenderingThread.h"
#include "TextureResource.h"

#include <cstddef>
#include <span>

#include "fudo/core/base/Result.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindCommand.h"
#include "fudo/sim/wind/WindVelocity.h"

bool UFudoWind::EnqueueSetAmbientWind(const FVector& Velocity)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("EnqueueSetAmbientWind: the Fudo world of this wind has ended"));
        return false;
    }
    const fudo::sim::SetAmbientWindCommand command{ FudoConversion::ToFudoWindVelocity(Velocity) };
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        LogFudoError(TEXT("EnqueueSetAmbientWind"), result.GetError());
        return false;
    }
    return true;
}

int32 UFudoWind::AddForce(UObject* Owner, const FBox& Box, const FVector& Velocity, float Rate)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("AddForce: the Fudo world of this wind has ended"));
        return 0;
    }
    const int32 id = ForceOwners.Add(TEXT("AddForce"), Owner, Box);
    if (id == 0)
    {
        return 0;
    }
    const fudo::sim::SetWindForceCommand command{
        static_cast<uint32_t>(id),
        FudoConversion::ToFudo(Box.Min),
        FudoConversion::ToFudo(Box.Max),
        FudoConversion::ToFudoWindVelocity(Velocity),
        Rate,
    };
    if (const fudo::core::ValidationResult result = FudoWorld->Enqueue(command); result.HasError())
    {
        ForceOwners.Remove(id);
        LogFudoError(TEXT("AddForce"), result.GetError());
        return 0;
    }
    return id;
}

bool UFudoWind::RemoveForce(int32 ForceId)
{
    if (FudoWorld == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("RemoveForce: the Fudo world of this wind has ended"));
        return false;
    }
    if (!ForceOwners.Remove(ForceId))
    {
        UE_LOG(LogFudo, Warning, TEXT("RemoveForce: %d is not a force that is placed"), ForceId);
        return false;
    }
    // Removing never fails
    verify(!FudoWorld->Enqueue(fudo::sim::RemoveWindForceCommand{ static_cast<uint32_t>(ForceId) }).HasError());
    return true;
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
    const fudo::sim::Wind& wind = *FudoWorld->GetWind();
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
    const int64 maxSize = static_cast<int64>(GMaxVolumeTextureDimensions);
    if (CellCounts.X > maxSize || CellCounts.Y > maxSize || CellCounts.Z > maxSize)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("GetVelocityTexture: the wind has %lld x %lld x %lld cells, more than a volume texture can have (%lld)"),
            CellCounts.X,
            CellCounts.Y,
            CellCounts.Z,
            maxSize);
        return nullptr;
    }

    VelocityTexture = UVolumeTexture::CreateTransient(static_cast<int32>(CellCounts.X),
        static_cast<int32>(CellCounts.Y),
        static_cast<int32>(CellCounts.Z),
        PF_A32B32G32R32F,
        TEXT("FudoWindVelocity"));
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

    // --- The area of the wind: the box around its chunks ---
    const fudo::sim::Wind& wind = *world.GetWind();
    if (wind.GetChunkCount() == 0)
    {
        return;
    }
    const fudo::core::GridSpace space = wind.GetSpace();
    fudo::core::ChunkCoord firstChunk{ TNumericLimits<int32>::Max(), TNumericLimits<int32>::Max(), TNumericLimits<int32>::Max() };
    fudo::core::ChunkCoord lastChunk{ TNumericLimits<int32>::Min(), TNumericLimits<int32>::Min(), TNumericLimits<int32>::Min() };
    for (int32 i = 0; i < wind.GetChunkCount(); ++i)
    {
        const fudo::core::ChunkCoord chunk = wind.GetChunkCoord(i);
        for (int32 axis = 0; axis < fudo::core::ChunkCoord::AxisCount; ++axis)
        {
            firstChunk[axis] = FMath::Min(firstChunk[axis], chunk[axis]);
            lastChunk[axis] = FMath::Max(lastChunk[axis], chunk[axis]);
        }
    }
    const int64 chunkSize = fudo::core::GetChunkSizeInCells(space);
    FirstCell = FudoConversion::FromFudoCell(fudo::core::ChunkToCell(space, firstChunk));
    // In int64 and double: the far side of a chunk at the end of the coordinates is one past int32
    CellCounts = FInt64Vector((static_cast<int64>(lastChunk.X) - firstChunk.X + 1) * chunkSize,
        (static_cast<int64>(lastChunk.Y) - firstChunk.Y + 1) * chunkSize,
        (static_cast<int64>(lastChunk.Z) - firstChunk.Z + 1) * chunkSize);
    const double cellSize = FudoConversion::FromFudoLength(space.CellSize);
    const FVector first(FirstCell);
    VelocityBounds = FBox(first * cellSize, (first + FVector(CellCounts.X, CellCounts.Y, CellCounts.Z)) * cellSize);
}

void UFudoWind::Disconnect()
{
    FudoWorld = nullptr;
}

void UFudoWind::Update()
{
    if (FudoWorld != nullptr)
    {
        // Removing never fails
        ForceOwners.RemoveGone(
            [this](int32 id) { verify(!FudoWorld->Enqueue(fudo::sim::RemoveWindForceCommand{ static_cast<uint32_t>(id) }).HasError()); });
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
    const fudo::sim::Wind& wind = *FudoWorld->GetWind();
    TextureRevision = wind.GetRevision();
    FTextureResource* resource = VelocityTexture->GetResource();
    if (resource == nullptr)
    {
        return;
    }

    const fudo::core::GridSpace space = wind.GetSpace();
    const int32 cellsPerChunk = fudo::core::GetCellsPerChunk(space);
    // The texture exists, so GetVelocityTexture has checked that the size fits in int32
    const int32 sizeX = static_cast<int32>(CellCounts.X);
    const int32 sizeY = static_cast<int32>(CellCounts.Y);
    const int32 sizeZ = static_cast<int32>(CellCounts.Z);

    // Cells without a chunk stay 0 (the area is a box around the chunks)
    TArray<FLinearColor> texels;
    texels.SetNumZeroed(sizeX * sizeY * sizeZ);
    TArray<fudo::sim::WindVelocity> velocities;
    velocities.SetNum(cellsPerChunk);
    for (int32 i = 0; i < wind.GetChunkCount(); ++i)
    {
        wind.GetVelocities(i, std::span<fudo::sim::WindVelocity>(velocities.GetData(), static_cast<std::size_t>(velocities.Num())));
        const fudo::core::CellCoord firstCellOfChunk = fudo::core::ChunkToCell(space, wind.GetChunkCoord(i));
        for (int32 index = 0; index < cellsPerChunk; ++index)
        {
            const fudo::core::CellCoord cell = firstCellOfChunk + fudo::core::IndexToLocal(space, index);
            const int32 x = cell.X - FirstCell.X;
            const int32 y = cell.Y - FirstCell.Y;
            const int32 z = cell.Z - FirstCell.Z;
            const FVector velocity = FudoConversion::FromFudoWindVelocity(velocities[index]);
            texels[(z * sizeY + y) * sizeX + x] =
                FLinearColor(static_cast<float>(velocity.X), static_cast<float>(velocity.Y), static_cast<float>(velocity.Z), 0.0f);
        }
    }

    // The render thread releases the resource only after the commands queued before, so it is still there when this runs
    ENQUEUE_RENDER_COMMAND(FudoUpdateWindVelocityTexture)
    ([resource, texels = MoveTemp(texels), sizeX, sizeY, sizeZ](FRHICommandListImmediate& rhiCommandList) {
        FRHITexture* texture = resource->GetTextureRHI();
        if (texture == nullptr)
        {
            return;
        }
        constexpr uint32 BytesPerTexel = sizeof(FLinearColor);
        const FUpdateTextureRegion3D region(0, 0, 0, 0, 0, 0, sizeX, sizeY, sizeZ);
        rhiCommandList.UpdateTexture3D(
            texture, 0, region, sizeX * BytesPerTexel, sizeX * sizeY * BytesPerTexel, reinterpret_cast<const uint8*>(texels.GetData()));
    });
}
