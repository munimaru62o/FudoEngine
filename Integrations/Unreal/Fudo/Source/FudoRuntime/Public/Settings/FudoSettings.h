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
     * @note The cook does not follow references from settings, so the FudoEditor module adds the table to the cook itself.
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

    // The water is only used in levels with an AFudoWaterArea

    /**
     * The edge of one column of water, in meters. A power of two, and not smaller than TerrainCellSize.
     * The same size as the terrain cells is best: with larger columns, a ditch narrower than a column may carry no water.
     */
    UPROPERTY(config, EditAnywhere, Category = "Water", meta = (Units = "Meters"))
    double WaterCellSize = 0.0;

    /** A water chunk has 2^WaterChunkShift columns along X and Y (e.g. 4 for 16). The area of the water is made of whole chunks. */
    UPROPERTY(config, EditAnywhere, Category = "Water")
    int32 WaterChunkShift = 0;

    /**
     * The typical depth of the water in the game, in meters. With the gravity of the level, it decides how fast waves travel
     * (about 3 m/s for 1 m with the gravity of the Earth), whatever the real depth of the water is.
     * Larger values need smaller steps (a larger StepsPerSecond) or larger columns.
     */
    UPROPERTY(config, EditAnywhere, Category = "Water", meta = (Units = "Meters"))
    double WaterPipeDepth = 0.0;

    /** How fast flows lose their speed, per second. 0 or more. Waves calm down sooner with larger values, and never with 0. */
    UPROPERTY(config, EditAnywhere, Category = "Water")
    double WaterFlowDamping = 0.0;

    /**
     * How strongly the ground slows the water that flows over it, without a unit. 0 or more, and 0 for no friction.
     * It slows shallow water far more than deep water, so a river on a slope gets a depth instead of running thin and fast.
     * About 0.013 is typical for a river. WaterFlowDamping has to be low enough too, since it limits how much water can flow down a slope.
     */
    UPROPERTY(config, EditAnywhere, Category = "Water")
    double WaterBottomFriction = 0.0;

    /**
     * How slow the water has to be to come to rest: the largest flow for each meter of its width, in m^2/s. 0 or more, and 0 for never.
     * Still water is then left out of the steps and of writing the textures until something moves it again. About 0.00001 is typical.
     * With larger values the water rests sooner, but keeps larger differences in its level.
     */
    UPROPERTY(config, EditAnywhere, Category = "Water")
    double WaterRestFlow = 0.0;

    /**
     * The edge of one wind cell, in meters. A power of two, and not smaller than TerrainCellSize.
     * A few meters is typical: the wind is calculated in 3D, and each cell costs far more than a column of water.
     */
    UPROPERTY(config, EditAnywhere, Category = "Wind", meta = (Units = "Meters"))
    double WindCellSize = 0.0;

    /**
     * How many times each step refines the pressure that keeps the air even, from 1 to 1000.
     * More iterations let the wind go around obstacles and respond to a new ambient wind across more cells, and cost more.
     */
    UPROPERTY(config, EditAnywhere, Category = "Wind")
    int32 WindPressureIterations = 0;

    /**
     * How often the wind is calculated again, in seconds (e.g. 0.5). In between, the wind of the last calculation is kept.
     * It is rounded to a whole number of steps (StepsPerSecond), and at least one step.
     * Each calculation costs a lot, so it is usually far longer than a step.
     * Longer times cost less, but follow the path of the air more roughly, and make the wind slower to respond to a new ambient wind or to digging.
     */
    UPROPERTY(config, EditAnywhere, Category = "Wind", meta = (Units = "Seconds"))
    double WindStepSeconds = 0.0;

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
