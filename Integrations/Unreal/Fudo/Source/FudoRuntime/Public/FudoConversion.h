// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "fudo/core/Coord.h"

/**
 * Conversions between UE's values and the core's.
 *
 * The axes point the same way in both (Z up, X forward, Y right), so only the unit changes:
 * UE uses centimeters and the core uses meters. Every conversion goes through here,
 * so no other code multiplies or divides by 100.
 * Cell coordinates are the same integers on both sides, only in different types.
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

[[nodiscard]] inline fudo::core::WorldPos ToFudo(const FVector& location)
{
    return fudo::core::WorldPos{ ToFudoLength(location.X), ToFudoLength(location.Y), ToFudoLength(location.Z) };
}

[[nodiscard]] inline FVector FromFudo(const fudo::core::WorldPos& pos)
{
    return FVector(FromFudoLength(pos.X), FromFudoLength(pos.Y), FromFudoLength(pos.Z));
}

[[nodiscard]] inline fudo::core::CellCoord ToFudoCell(const FIntVector& cell)
{
    return fudo::core::CellCoord{ cell.X, cell.Y, cell.Z };
}

[[nodiscard]] inline FIntVector FromFudoCell(const fudo::core::CellCoord& cell)
{
    return FIntVector(cell.X, cell.Y, cell.Z);
}
} // namespace FudoConversion
