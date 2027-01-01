// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <span>

#include "Containers/ArrayView.h"
#include "CoreMinimal.h"

#include "fudo/core/material/Material.h"
#include "fudo/core/space/Coord.h"
#include "fudo/terrain/TerrainCell.h"
#include "fudo/water/WaterVelocity.h"
#include "fudo/wind/WindVelocity.h"

/**
 * Conversions between UE's values and the core's.
 *
 * The axes point the same way in both (Z up, X forward, Y right), so only the unit changes:
 * UE uses centimeters and the core uses meters. Every conversion goes through here,
 * so no other code multiplies or divides by 100.
 * Cell and chunk coordinates are the same integers on both sides, only in different types.
 */
namespace FudoConversion
{
inline constexpr double CentimetersPerMeter = 100.0;

[[nodiscard]] inline double ToFudoLength(double centimeters)
{
    return centimeters / CentimetersPerMeter;
}

[[nodiscard]] inline double FromFudoLength(double meters)
{
    return meters * CentimetersPerMeter;
}

/**
 * The gravity of the core (m/s^2, the strength of the pull down along -Z) from the gravity of UE along Z (cm/s^2, e.g. UWorld::GetGravityZ),
 * which is negative when it pulls down.
 */
[[nodiscard]] inline double ToFudoGravity(double gravityZ)
{
    return -gravityZ / CentimetersPerMeter;
}

[[nodiscard]] inline fudo::core::WorldPos ToFudo(const FVector& location)
{
    return fudo::core::WorldPos{ ToFudoLength(location.X), ToFudoLength(location.Y), ToFudoLength(location.Z) };
}

[[nodiscard]] inline FVector FromFudo(const fudo::core::WorldPos& pos)
{
    return FVector(FromFudoLength(pos.X), FromFudoLength(pos.Y), FromFudoLength(pos.Z));
}

/** A water velocity from m/s to cm/s. The water flows only along X and Y, so Z is 0. */
[[nodiscard]] inline FVector FromFudoWaterVelocity(const fudo::water::WaterVelocity& velocity)
{
    return FVector(FromFudoLength(velocity.X), FromFudoLength(velocity.Y), 0.0);
}

/** A wind velocity from cm/s to m/s. */
[[nodiscard]] inline fudo::wind::WindVelocity ToFudoWindVelocity(const FVector& velocity)
{
    return fudo::wind::WindVelocity{
        static_cast<float>(ToFudoLength(velocity.X)),
        static_cast<float>(ToFudoLength(velocity.Y)),
        static_cast<float>(ToFudoLength(velocity.Z)),
    };
}

/** A wind velocity from m/s to cm/s. */
[[nodiscard]] inline FVector FromFudoWindVelocity(const fudo::wind::WindVelocity& velocity)
{
    return FVector(FromFudoLength(velocity.X), FromFudoLength(velocity.Y), FromFudoLength(velocity.Z));
}

[[nodiscard]] inline fudo::core::CellCoord ToFudoCell(const FIntVector& cell)
{
    return fudo::core::CellCoord{ cell.X, cell.Y, cell.Z };
}

[[nodiscard]] inline FIntVector FromFudoCell(const fudo::core::CellCoord& cell)
{
    return FIntVector(cell.X, cell.Y, cell.Z);
}

[[nodiscard]] inline FIntPoint FromFudoColumn(const fudo::core::ColumnCoord& column)
{
    return FIntPoint(column.X, column.Y);
}

[[nodiscard]] inline FIntVector FromFudoChunk(const fudo::core::ChunkCoord& chunk)
{
    return FIntVector(chunk.X, chunk.Y, chunk.Z);
}

/** An array for the core to read or write. From a TArray: ToFudoSpan(MakeArrayView(array)). */
template <class T>
[[nodiscard]] std::span<T> ToFudoSpan(TArrayView<T> array)
{
    return std::span<T>(array.GetData(), static_cast<std::size_t>(array.Num()));
}

/**
 * The core's material ID for a UE one, or unset if it is outside 0 to fudo::core::MaxMaterialId.
 * UE keeps material IDs in int32, since Blueprints have no uint16.
 */
[[nodiscard]] inline TOptional<fudo::core::MaterialId> ToFudoMaterialId(int32 id)
{
    if (id < 0 || id > fudo::core::MaxMaterialId)
    {
        return {};
    }
    return static_cast<fudo::core::MaterialId>(id);
}

/**
 * The core's fill of a terrain cell (fudo::terrain::TerrainCell::Fill) for a UE one: how high the material reaches from the bottom
 * of the cell, as a share of its height from 0 to 1. Unset if it is outside 0 to 1 (including NaN).
 * UE keeps it as a share, so the steps of the core (1/255 of a cell) stay inside the plugin.
 *
 * @note It is rounded to the nearest step, but any share above 0 gives at least the smallest one (fudo::terrain::MakeFill).
 */
[[nodiscard]] inline TOptional<uint8_t> ToFudoFill(float fill)
{
    // Written so that NaN is outside too
    if (!(fill >= 0.0f && fill <= 1.0f))
    {
        return {};
    }
    return fudo::terrain::MakeFill(fill);
}
} // namespace FudoConversion
