// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "fudo/world/World.h"

#include "FudoWorldSubsystem.generated.h"

class UDataTable;
struct FFudoMaterialRow;

/** Broadcast after the steps of a frame, if the frame ran at least one. */
DECLARE_MULTICAST_DELEGATE(FOnFudoWorldStepped);

/**
 * @class UFudoWorldSubsystem
 * @brief Owns the Fudo world of a game world, and advances it in fixed steps.
 *
 * The Fudo world is created from UFudoSettings when the game world begins play.
 * If the settings are invalid, the error is logged and there is no Fudo world (HasFudoWorld is false).
 * Only game and play-in-editor worlds get one, not the editor's own world.
 *
 * Each frame adds its time, and the world advances one step for every 1 / StepsPerSecond seconds,
 * so a frame may run no step or several (at most MaxStepsPerFrame).
 *
 * Usage:
 * @code
 * UFudoWorldSubsystem* fudo = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
 * FIntVector cell;
 * if (fudo->LocationToCell(hit.Location, cell))
 * {
 *     fudo->EnqueueSetMaterial(cell, stoneId);   // Applied at the next step
 * }
 * @endcode
 */
UCLASS()
class FUDORUNTIME_API UFudoWorldSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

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
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

    UFUNCTION(BlueprintPure, Category = "Fudo")
    bool HasFudoWorld() const { return FudoWorld.IsSet(); }

    /**
     * Queues an edit that sets the material of a terrain cell. It is applied at the next step.
     * Returns false and logs why if there is no Fudo world or the material is not registered (nothing is queued then).
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo")
    bool EnqueueSetMaterial(const FIntVector& Cell, int32 MaterialId);

    /**
     * Queues an edit that sets the material of every terrain cell from Min to Max (both included). It is applied at the next step.
     * Returns false and logs why if there is no Fudo world, Min is above Max on an axis, the box has more than MaxFillCells cells,
     * or the material is not registered (nothing is queued then).
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo")
    bool EnqueueFillBox(const FIntVector& Min, const FIntVector& Max, int32 MaterialId);

    /** The material ID of a terrain cell, or 0 (the empty material) if there is no Fudo world. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    int32 GetMaterial(const FIntVector& Cell) const;

    /**
     * The terrain cell that contains a location.
     * Returns false if there is no Fudo world, or the location is outside the range of cell coordinates (including NaN).
     */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    bool LocationToCell(const FVector& Location, FIntVector& OutCell) const;

    /** The center of a terrain cell. Returns (0, 0, 0) if there is no Fudo world. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    FVector CellToLocation(const FIntVector& Cell) const;

    /**
     * The terrain cells whose centers are inside a box (cm), from OutMin to OutMax (both included), e.g. for EnqueueFillBox.
     * Returns false if there is no Fudo world, the box is not valid or outside the range of cell coordinates (including NaN),
     * or no cell center is inside on some axis (e.g. a box thinner than a cell).
     */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    bool BoxToCells(const FBox& Box, FIntVector& OutMin, FIntVector& OutMax) const;

    /**
     * The first filled terrain cell (any material but the empty one) on the segment from Start to End (cm),
     * e.g. to pick the cell the player looks at.
     * OutCellBefore is the cell before it on the segment, which shares the face the segment entered through
     * (e.g. where to place a material on the hit surface). If Start is inside a filled cell, both are that cell.
     * Returns false if there is no Fudo world, an end is outside the range of cell coordinates (including NaN),
     * or no filled cell is on the segment.
     */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    bool TraceTerrain(const FVector& Start, const FVector& End, FIntVector& OutHitCell, FIntVector& OutCellBefore) const;

    /** The edge of a terrain cell, in centimeters. Returns 0 if there is no Fudo world. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    double GetCellSize() const;

    /**
     * The Fudo world, for reading it from C++ (e.g. the changed chunks to draw), or null if there is none.
     *
     * @warning The pointer is invalidated when the subsystem is deinitialized (the game world ends).
     */
    const fudo::world::World* GetFudoWorld() const { return FudoWorld.GetPtrOrNull(); }

    /**
     * The row of the materials table with an ID, for what the game keeps per material (e.g. its color), or null if there is none.
     *
     * The row is found again on each call, so it follows edits to the table in the editor.
     *
     * @warning The pointer is invalidated when the subsystem is deinitialized, or when the table is edited or reimported.
     *          Call this each time instead of keeping the pointer.
     */
    const FFudoMaterialRow* FindMaterialRow(int32 MaterialId) const;

  protected:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

  private:
    /** Builds the Fudo world from UFudoSettings. Logs the error and leaves FudoWorld unset if it fails. */
    void CreateFudoWorld();

  public:
    /** Broadcast after the steps of a frame (e.g. for a view to read the chunks that changed). Not broadcast in a frame without a step. */
    FOnFudoWorldStepped OnStepped;

  private:
    TOptional<fudo::world::World> FudoWorld;

    /** The materials table the world was created from, kept loaded for FindMaterialRow. */
    UPROPERTY()
    TObjectPtr<UDataTable> MaterialsTable;

    /**
     * The row names of MaterialsTable by material ID.
     * Names are kept instead of row addresses, since the rows move when the table is edited or reimported.
     */
    TMap<int32, FName> MaterialRowNames;

    /** Seconds per step, from UFudoSettings::StepsPerSecond. */
    float StepSeconds = 0.0f;

    /** From UFudoSettings::MaxStepsPerFrame. */
    int32 MaxStepsPerFrame = 0;

    /** The game time not yet advanced by a step, in seconds. Always less than StepSeconds after a frame. */
    float PendingSeconds = 0.0f;
};
