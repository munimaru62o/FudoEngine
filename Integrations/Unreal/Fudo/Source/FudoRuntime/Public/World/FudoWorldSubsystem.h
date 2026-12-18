// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "fudo/world/World.h"

#include "FudoWorldSubsystem.generated.h"

class UDataTable;
class UFudoTerrain;
class UFudoWater;
class UFudoWind;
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
 * What belongs to one module of the Fudo world is in its own object (the terrain in UFudoTerrain, the water in UFudoWater,
 * the wind in UFudoWind). The world has water only if the level has an AFudoWaterArea, and wind only if it has an AFudoWindArea.
 * The terrain starts empty, except for what the AFudoCaptureAreas of the level capture, or for the terrain baked
 * in an AFudoBakedTerrain. The captured cells are applied at the first step, before the edits that actors queue
 * when they begin play.
 *
 * Usage:
 * @code
 * UFudoWorldSubsystem* fudo = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
 * if (UFudoTerrain* terrain = fudo->GetTerrain(); terrain != nullptr)
 * {
 *     terrain->EnqueueSetMaterial(cell, stoneId);   // Applied at the next step
 * }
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

    /** The terrain, to edit and read its cells. Null if there is no Fudo world. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    UFudoTerrain* GetTerrain() const { return Terrain; }

    /** The water, to add and read water. Null if there is no Fudo world, or the level has no AFudoWaterArea. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    UFudoWater* GetWater() const { return Water; }

    /** The wind, to change and read the wind. Null if there is no Fudo world, or the level has no AFudoWindArea. */
    UFUNCTION(BlueprintPure, Category = "Fudo")
    UFudoWind* GetWind() const { return Wind; }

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

    /** Uses FudoWorld, so it is disconnected before FudoWorld is destroyed. Null if there is no Fudo world. */
    UPROPERTY()
    TObjectPtr<UFudoTerrain> Terrain;

    /** Uses FudoWorld like Terrain does. Null if the Fudo world has no water. */
    UPROPERTY()
    TObjectPtr<UFudoWater> Water;

    /** Uses FudoWorld like Terrain does. Null if the Fudo world has no wind. */
    UPROPERTY()
    TObjectPtr<UFudoWind> Wind;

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
