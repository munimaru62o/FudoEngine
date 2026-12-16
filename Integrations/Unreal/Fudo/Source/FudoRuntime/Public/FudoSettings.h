// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"

#include "FudoSettings.generated.h"

class UDataTable;

/**
 * @class UFudoSettings
 * @brief The project's settings for the Fudo world, under Project Settings > Plugins > Fudo.
 *
 * They are saved in the project's Config/DefaultFudo.ini.
 * Every value starts invalid (0 or none) instead of a value written in code,
 * so a project that forgets to set one gets an error when the world is created.
 */
UCLASS(config = Fudo, defaultconfig, meta = (DisplayName = "Fudo"))
class FUDORUNTIME_API UFudoSettings : public UDeveloperSettings
{
    GENERATED_BODY()

  public:
    UFudoSettings();

  public:
    /**
     * The materials, as rows of FFudoMaterialRow. One row must have Id 0 (the empty material).
     *
     * @warning A packaged build does not include an asset that only a setting refers to:
     *          add the table's folder to Project Settings > Packaging > Additional Asset Directories to Cook.
     */
    UPROPERTY(config, EditAnywhere, Category = "Materials", meta = (RequiredAssetDataTags = "RowStructure=/Script/FudoRuntime.FudoMaterialRow"))
    TSoftObjectPtr<UDataTable> MaterialsTable;

    /** The edge of one terrain cell, in meters. A power of two (e.g. 0.5). */
    UPROPERTY(config, EditAnywhere, Category = "Terrain", meta = (Units = "Meters"))
    double TerrainCellSize = 0.0;

    /** A terrain chunk has 2^TerrainChunkShift cells along each axis (e.g. 4 for 16). */
    UPROPERTY(config, EditAnywhere, Category = "Terrain")
    int32 TerrainChunkShift = 0;

    /**
     * How many changed terrain chunks are remembered for readers such as the display.
     * A reader that misses more than this rebuilds everything, so it is a trade-off between memory and rebuilds.
     */
    UPROPERTY(config, EditAnywhere, Category = "Terrain")
    int32 TerrainMaxTrackedChunks = 0;

    /** How many fixed steps the world advances per second of game time. */
    UPROPERTY(config, EditAnywhere, Category = "Simulation")
    int32 StepsPerSecond = 0;

    /**
     * The most steps in one frame. When a frame is slower than this many steps,
     * the rest of its time is dropped (the world runs slower) instead of making the next frames slower still.
     */
    UPROPERTY(config, EditAnywhere, Category = "Simulation")
    int32 MaxStepsPerFrame = 0;
};
