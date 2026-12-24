// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Grid/FudoGridSpace.h"
#include "UObject/Object.h"

#include "fudo/core/material/Material.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/world/World.h"

#include "FudoTerrain.generated.h"

/**
 * @class UFudoTerrain
 * @brief The terrain of a Fudo world: edits its cells and reads them.
 *
 * Get it with UFudoWorldSubsystem::GetTerrain.
 * It can be kept in a variable. After the game world ends, its functions do nothing and return the values they return on failure.
 *
 * Usage:
 * @code
 * UFudoTerrain* terrain = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetTerrain();
 * FIntVector cell;
 * if (terrain != nullptr && UFudoGridLibrary::LocationToCell(terrain->GetSpace(), hit.Location, cell))
 * {
 *     terrain->EnqueueSetMaterial(cell, stoneId);   // Applied at the next step
 * }
 * @endcode
 */
UCLASS(BlueprintType)
class FUDORUNTIME_API UFudoTerrain : public UObject
{
    GENERATED_BODY()

    // Calls Connect and Disconnect, which are private since nothing else may do so
    friend class UFudoWorldSubsystem;

  public:
    /** The material ID of the empty material (e.g. air), which digging sets. */
    static constexpr int32 EmptyMaterialId = fudo::core::EmptyMaterialId;

    /**
     * The most cells one EnqueueFillBox may fill (2^24, a box of 256 x 256 x 256).
     * The edit is one small command, but applying it writes every cell and creates the chunks it covers,
     * so a wrong range could otherwise stall the step or use up memory.
     */
    static constexpr int64 MaxFillCells = int64{ 1 } << 24;

  public:
    /**
     * Queues an edit that sets the material of a cell, and how high it fills the cell. It is applied at the next step.
     * Fill is how high the material reaches from the bottom of the cell, as a share of its height from 0 to 1,
     * e.g. to make a gentle slope with a flat top in each cell. The empty material, or a Fill of 0, digs the cell.
     * Returns false and logs why if the material is not registered, Fill is outside 0 to 1 (or not a number),
     * or the game world has ended (nothing is queued then).
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Terrain")
    bool EnqueueSetMaterial(const FIntVector& Cell, int32 MaterialId, float Fill = 1.0f);

    /**
     * Queues an edit that sets the material of every cell from Min to Max (both included), and how high it fills each of them
     * (the same Fill for all, as in EnqueueSetMaterial). It is applied at the next step.
     * Returns false and logs why if Min is above Max on an axis, the box has more than MaxFillCells cells,
     * the material is not registered, Fill is outside 0 to 1 (or not a number), or the game world has ended (nothing is queued then).
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Terrain")
    bool EnqueueFillBox(const FIntVector& Min, const FIntVector& Max, int32 MaterialId, float Fill = 1.0f);

    /** The material ID of a cell, as in the materials table. 0 (the empty material) if nothing was placed there. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Terrain")
    int32 GetMaterialId(const FIntVector& Cell) const;

    /**
     * The ground at a location seen from above (its height is not used): the top of the highest solid cell of the column of cells there,
     * e.g. to place something on it. It is flat within a column. What is under it (e.g. a tunnel) and materials that are not solid are ignored.
     * OutHeight is in cm, and OutMaterialId is the material of that cell, as in the materials table.
     * Returns false if the column has no solid cell, the location is outside the range of cell coordinates (including NaN),
     * or the game world has ended.
     *
     * To read many columns from C++ (e.g. to make a mesh of the surface), call fudo::terrain::Terrain::FindGround for each instead,
     * with the terrain and the materials of UFudoWorldSubsystem::GetFudoWorld. It takes the X and Y of the cells, and heights are in meters.
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Terrain")
    bool FindGround(const FVector& Location, double& OutHeight, int32& OutMaterialId) const;

    /** The space of the cells, for the conversions of UFudoGridLibrary. */
    UFUNCTION(BlueprintPure, Category = "Fudo|Terrain")
    FFudoGridSpace GetSpace() const;

    /**
     * The first filled cell (any material but the empty one) on the segment from Start to End (cm),
     * e.g. to pick the cell the player looks at.
     * OutCellBefore is the cell before it on the segment, which shares the face the segment entered through
     * (e.g. where to place a material on the hit surface). If Start is inside a filled cell, both are that cell.
     * Returns false if an end is outside the range of cell coordinates (including NaN), or no filled cell is on the segment.
     */
    UFUNCTION(BlueprintPure, Category = "Fudo|Terrain")
    bool Trace(const FVector& Start, const FVector& End, FIntVector& OutHitCell, FIntVector& OutCellBefore) const;

  private:
    /** Makes the functions use world, which must have a terrain and stay valid until Disconnect. */
    void Connect(fudo::world::World& world);

    /** Makes the functions do nothing from now on. Called before the world is destroyed. */
    void Disconnect();

    /** Queues an edit. Returns false and logs why if it fails, with the name of the calling function. */
    bool Enqueue(const TCHAR* functionName, const fudo::terrain::EditCommand& command);

  private:
    /** The world of the subsystem that created this, or null after the game world ended. It always has a terrain. */
    fudo::world::World* FudoWorld = nullptr;
};
