// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Grid/FudoGridSpace.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "FudoGridLibrary.generated.h"

/**
 * @class UFudoGridLibrary
 * @brief Conversions between locations (cm) and the cells of a grid.
 *
 * The functions only use their arguments, so they work for any grid.
 * What needs the contents of a grid (e.g. its materials) is in the object of that grid (e.g. UFudoTerrain).
 *
 * Usage:
 * @code
 * const FFudoGridSpace space = terrain->GetSpace();
 * FIntVector cell;
 * if (UFudoGridLibrary::LocationToCell(space, hit.Location, cell)) { ... }
 * @endcode
 */
UCLASS()
class FUDORUNTIME_API UFudoGridLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

  public:
    /**
     * The cell that contains a location.
     * Returns false if Space is not set (see FFudoGridSpace),
     * or the location is outside the range of cell coordinates (including NaN).
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Grid")
    static bool LocationToCell(const FFudoGridSpace& Space, const FVector& Location, FIntVector& OutCell);

    /** The center of a cell. Returns (0, 0, 0) if Space is not set. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Grid")
    static FVector CellToLocation(const FFudoGridSpace& Space, const FIntVector& Cell);

    /**
     * The cells whose centers are inside a box (cm), from OutMin to OutMax (both included),
     * e.g. for UFudoTerrain::EnqueueFillBox.
     * Returns false if Space is not set, the box is not valid or outside the range of cell coordinates (including NaN),
     * or no cell center is inside on some axis (e.g. a box thinner than a cell).
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Grid")
    static bool BoxToCells(const FFudoGridSpace& Space, const FBox& Box, FIntVector& OutMin, FIntVector& OutMax);

    /** The edge of a cell, in centimeters. Returns 0 if Space is not set. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Grid")
    static double GetCellSize(const FFudoGridSpace& Space);
};
