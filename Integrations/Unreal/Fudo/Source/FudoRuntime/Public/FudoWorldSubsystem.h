// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "fudo/world/World.h"

#include "FudoWorldSubsystem.generated.h"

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
 * const FIntVector cell = fudo->LocationToCell(hit.Location);
 * fudo->EnqueueSetMaterial(cell, stoneId);   // Applied at the next step
 * @endcode
 */
UCLASS()
class FUDORUNTIME_API UFudoWorldSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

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

    /** The material ID of a terrain cell, or 0 (the empty material) if there is no Fudo world. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    int32 GetMaterial(const FIntVector& Cell) const;

    /** The terrain cell that contains a location. Returns (0, 0, 0) if there is no Fudo world. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    FIntVector LocationToCell(const FVector& Location) const;

    /** The center of a terrain cell. Returns (0, 0, 0) if there is no Fudo world. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    FVector CellToLocation(const FIntVector& Cell) const;

    /** The edge of a terrain cell, in centimeters. Returns 0 if there is no Fudo world. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    double GetCellSize() const;

    /**
     * The Fudo world, for reading it from C++ (e.g. the changed chunks to draw), or null if there is none.
     *
     * @warning The pointer is invalidated when the subsystem is deinitialized (the game world ends).
     */
    const fudo::world::World* GetFudoWorld() const { return FudoWorld.GetPtrOrNull(); }

  protected:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

  private:
    /** Builds the Fudo world from UFudoSettings. Logs the error and leaves FudoWorld unset if it fails. */
    void CreateFudoWorld();

  private:
    TOptional<fudo::world::World> FudoWorld;

    /** Seconds per step, from UFudoSettings::StepsPerSecond. */
    double StepSeconds = 0.0;

    /** From UFudoSettings::MaxStepsPerFrame. */
    int32 MaxStepsPerFrame = 0;

    /** The game time not yet advanced by a step, in seconds. Always less than StepSeconds after a frame. */
    double PendingSeconds = 0.0;
};
