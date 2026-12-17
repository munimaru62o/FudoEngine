// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Grid/FudoGridLibrary.h"

#include "Grid/FudoConversion.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/GridSpace.h"

bool UFudoGridLibrary::LocationToCell(const FFudoGridSpace& Space, const FVector& Location, FIntVector& OutCell)
{
    OutCell = FIntVector::ZeroValue;
    if (!Space.IsSet())
    {
        return false;
    }
    // The location comes from outside (e.g. Blueprint), so the checked conversion is used:
    // WorldToCell checks the range only with FUDO_ASSERT, which is compiled out of optimized builds
    const fudo::core::Result<fudo::core::CellCoord> cell = fudo::core::TryWorldToCell(Space.GetSpace(), FudoConversion::ToFudo(Location));
    if (cell.HasError())
    {
        return false;
    }
    OutCell = FudoConversion::FromFudoCell(*cell);
    return true;
}

FVector UFudoGridLibrary::CellToLocation(const FFudoGridSpace& Space, const FIntVector& Cell)
{
    if (!Space.IsSet())
    {
        return FVector::ZeroVector;
    }
    return FudoConversion::FromFudo(fudo::core::CellToWorldCenter(Space.GetSpace(), FudoConversion::ToFudoCell(Cell)));
}

bool UFudoGridLibrary::BoxToCells(const FFudoGridSpace& Space, const FBox& Box, FIntVector& OutMin, FIntVector& OutMax)
{
    OutMin = FIntVector::ZeroValue;
    OutMax = FIntVector::ZeroValue;
    if (!Space.IsSet() || !Box.IsValid)
    {
        return false;
    }
    const fudo::core::Result<fudo::core::CellBox> cells =
        fudo::core::WorldBoxToCells(Space.GetSpace(), FudoConversion::ToFudo(Box.Min), FudoConversion::ToFudo(Box.Max));
    if (cells.HasError() || fudo::core::IsEmpty(*cells))
    {
        return false;
    }
    OutMin = FudoConversion::FromFudoCell(cells->Min);
    OutMax = FudoConversion::FromFudoCell(cells->Max);
    return true;
}

double UFudoGridLibrary::GetCellSize(const FFudoGridSpace& Space)
{
    return FudoConversion::FromFudoLength(Space.GetSpace().CellSize);
}
