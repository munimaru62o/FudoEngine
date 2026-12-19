// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/world/World.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

#include "fudo/core/space/ColumnSpace.h"
#include "fudo/terrain/Serialization.h"
#include "rules/WaterGroundUpdater.h"
#include "rules/WindObstacleUpdater.h"

namespace fudo::world
{
namespace
{
/** Creates the water with every chunk of the area, on a flat ground at the floor of the area. */
core::Result<sim::Water> CreateWater(const sim::WaterDesc& desc, const WaterAreaDesc& area, double gravity)
{
    core::Result<sim::Water> water = sim::Water::Create(desc, gravity);
    if (water.HasError())
    {
        return water;
    }
    if (area.MinChunk.X > area.MaxChunk.X || area.MinChunk.Y > area.MaxChunk.Y)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the WaterAreaDesc has MinChunk above MaxChunk on an axis");
    }
    if (!core::IsChunkInCellRange(desc.Space, area.MinChunk) || !core::IsChunkInCellRange(desc.Space, area.MaxChunk))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the WaterAreaDesc reaches outside the range of column coordinates");
    }

    const std::vector<float> floorHeights(static_cast<std::size_t>(core::GetCellsPerChunk(desc.Space)), area.FloorHeight);
    // int64_t, since the last chunk can be the largest int32_t
    for (int64_t y = area.MinChunk.Y; y <= area.MaxChunk.Y; ++y)
    {
        for (int64_t x = area.MinChunk.X; x <= area.MaxChunk.X; ++x)
        {
            const core::ColumnChunkCoord chunk{ static_cast<int32_t>(x), static_cast<int32_t>(y) };
            if (const core::ValidationResult created = water->CreateChunk(chunk, floorHeights); created.HasError())
            {
                return core::Unexpected{ created.GetError() };
            }
        }
    }
    return water;
}

/** Creates the wind with every chunk of the area. */
core::Result<sim::Wind> CreateWind(const sim::WindDesc& desc, const WindAreaDesc& area)
{
    core::Result<sim::Wind> wind = sim::Wind::Create(desc);
    if (wind.HasError())
    {
        return wind;
    }
    if (area.MinChunk.X > area.MaxChunk.X || area.MinChunk.Y > area.MaxChunk.Y || area.MinChunk.Z > area.MaxChunk.Z)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the WindAreaDesc has MinChunk above MaxChunk on an axis");
    }
    if (!core::IsChunkInCellRange(desc.Space, area.MinChunk) || !core::IsChunkInCellRange(desc.Space, area.MaxChunk))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the WindAreaDesc reaches outside the range of cell coordinates");
    }

    // int64_t, since the last chunk can be the largest int32_t
    for (int64_t z = area.MinChunk.Z; z <= area.MaxChunk.Z; ++z)
    {
        for (int64_t y = area.MinChunk.Y; y <= area.MaxChunk.Y; ++y)
        {
            for (int64_t x = area.MinChunk.X; x <= area.MaxChunk.X; ++x)
            {
                const core::ChunkCoord chunk{ static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(z) };
                if (const core::ValidationResult created = wind->CreateChunk(chunk); created.HasError())
                {
                    return core::Unexpected{ created.GetError() };
                }
            }
        }
    }
    return wind;
}
/**
 * How many Steps of the world one step of the wind lasts: windStepSeconds / worldStepSeconds, which must be a whole number.
 *
 * @param worldStepSeconds More than 0.
 * @param windStepSeconds  Has passed sim::Validate.
 */
core::Result<int32_t> GetWindStepInterval(double worldStepSeconds, double windStepSeconds)
{
    // The most Steps one step of the wind may last (e.g. over 9 hours with 30 Steps per second)
    constexpr double MaxInterval = 1.0e6;
    // How far the ratio may be from a whole number, relative to it, e.g. for 0.5 / (1.0 / 30.0), which is not exactly 15 in double
    constexpr double RatioTolerance = 1.0e-6;
    const double ratio = windStepSeconds / worldStepSeconds;
    const double interval = std::round(ratio);
    // Written so that NaN fails too
    if (!(interval >= 1.0 && interval <= MaxInterval) || std::abs(ratio - interval) > RatioTolerance * interval)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument,
            "the StepSeconds of the wind must be the StepSeconds of the world times a whole number (up to a million)");
    }
    return static_cast<int32_t>(interval);
}
} // namespace

core::Result<World> World::Create(const WorldDesc& desc)
{
    core::Result<core::MaterialRegistry> materials = core::MaterialRegistry::Create(desc.EmptyMaterial);
    if (materials.HasError())
    {
        return core::Unexpected{ materials.GetError() };
    }
    for (const core::MaterialDef& material : desc.Materials)
    {
        if (const core::ValidationResult registered = materials->Register(material); registered.HasError())
        {
            return core::Unexpected{ registered.GetError() };
        }
    }

    std::unique_ptr<terrain::Terrain> terrainModule;
    if (desc.Terrain != nullptr)
    {
        core::Result<terrain::Terrain> created =
            desc.TerrainData.empty() ? terrain::Terrain::Create(*desc.Terrain) : terrain::Deserialize(*desc.Terrain, *materials, desc.TerrainData);
        if (created.HasError())
        {
            return core::Unexpected{ created.GetError() };
        }
        terrainModule = std::make_unique<terrain::Terrain>(std::move(*created));
    }

    // Written so that NaN fails too
    if ((desc.Water != nullptr || desc.Wind != nullptr) && !(std::isfinite(desc.StepSeconds) && desc.StepSeconds > 0.0))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WorldDesc::StepSeconds must be more than 0 in a world with water or wind");
    }

    std::unique_ptr<sim::Water> waterModule;
    if (desc.Water != nullptr)
    {
        // The water advances at every Step
        if (desc.Water->StepSeconds != desc.StepSeconds)
        {
            return core::MakeError(core::ErrorCode::InvalidArgument, "the StepSeconds of the water must be the same as the world's");
        }
        core::Result<sim::Water> created = CreateWater(*desc.Water, desc.WaterArea, desc.Gravity);
        if (created.HasError())
        {
            return core::Unexpected{ created.GetError() };
        }
        waterModule = std::make_unique<sim::Water>(std::move(*created));
    }

    std::unique_ptr<sim::Wind> windModule;
    if (desc.Wind != nullptr)
    {
        core::Result<sim::Wind> created = CreateWind(*desc.Wind, desc.WindArea);
        if (created.HasError())
        {
            return core::Unexpected{ created.GetError() };
        }
        windModule = std::make_unique<sim::Wind>(std::move(*created));
    }
    // Checked after the wind, whose StepSeconds CreateWind has validated
    int32_t windStepInterval = 1;
    if (desc.Wind != nullptr)
    {
        const core::Result<int32_t> interval = GetWindStepInterval(desc.StepSeconds, desc.Wind->StepSeconds);
        if (interval.HasError())
        {
            return core::Unexpected{ interval.GetError() };
        }
        windStepInterval = *interval;
    }

    std::unique_ptr<rules::WaterGroundUpdater> waterGroundUpdater;
    if (terrainModule != nullptr && waterModule != nullptr)
    {
        core::Result<rules::WaterGroundUpdater> created =
            rules::WaterGroundUpdater::Create(terrainModule->GetSpace(), waterModule->GetSpace(), desc.WaterArea);
        if (created.HasError())
        {
            return core::Unexpected{ created.GetError() };
        }
        waterGroundUpdater = std::make_unique<rules::WaterGroundUpdater>(std::move(*created));
    }

    std::unique_ptr<rules::WindObstacleUpdater> windObstacleUpdater;
    if (terrainModule != nullptr && windModule != nullptr)
    {
        core::Result<rules::WindObstacleUpdater> created =
            rules::WindObstacleUpdater::Create(terrainModule->GetSpace(), windModule->GetSpace(), desc.WindArea);
        if (created.HasError())
        {
            return core::Unexpected{ created.GetError() };
        }
        windObstacleUpdater = std::make_unique<rules::WindObstacleUpdater>(std::move(*created));
    }

    return World(std::move(*materials),
        std::move(terrainModule),
        std::move(waterModule),
        std::move(windModule),
        std::move(waterGroundUpdater),
        std::move(windObstacleUpdater),
        windStepInterval,
        desc.Profiler);
}

World::World(core::MaterialRegistry&& materials, std::unique_ptr<terrain::Terrain> terrainModule, std::unique_ptr<sim::Water> waterModule,
    std::unique_ptr<sim::Wind> windModule, std::unique_ptr<rules::WaterGroundUpdater> waterGroundUpdater,
    std::unique_ptr<rules::WindObstacleUpdater> windObstacleUpdater, int32_t windStepInterval, const core::Profiler& profiler)
    : Materials(std::move(materials))
    , Terrain(std::move(terrainModule))
    , Water(std::move(waterModule))
    , Wind(std::move(windModule))
    , WaterGroundUpdater(std::move(waterGroundUpdater))
    , WindObstacleUpdater(std::move(windObstacleUpdater))
    , Profiler(profiler)
    , WindStepInterval(windStepInterval)
{
    if (Water != nullptr)
    {
        Water->SetProfiler(profiler);
    }
    if (Wind != nullptr)
    {
        Wind->SetProfiler(profiler);
    }
}

World::World(World&&) noexcept = default;
World::~World() = default;
World& World::operator=(World&&) noexcept = default;

void World::Step()
{
    const core::ProfileScope stepScope(Profiler, "Fudo World Step");

    // 1. Apply the edits queued since the last step
    if (Terrain != nullptr)
    {
        const core::ProfileScope scope(Profiler, "Fudo Terrain Edits");
        Terrain->ApplyCommands();
    }

    // 2. Pass the changes from module to module
    if (WaterGroundUpdater != nullptr)
    {
        const core::ProfileScope scope(Profiler, "Fudo Water Ground");
        WaterGroundUpdater->Update(*Terrain, Materials, *Water);
    }
    if (WindObstacleUpdater != nullptr)
    {
        const core::ProfileScope scope(Profiler, "Fudo Wind Obstacles");
        WindObstacleUpdater->Update(*Terrain, Materials, *Wind);
    }

    // 3. Advance the simulations
    if (Water != nullptr)
    {
        const core::ProfileScope scope(Profiler, "Fudo Water Step");
        Water->Step();
    }
    // The wind advances at the first Step, then once every WindStepInterval Steps.
    // The obstacles above are updated at every Step anyway, so the wind sees the latest terrain when it advances
    if (Wind != nullptr)
    {
        if (StepsUntilWind == 0)
        {
            const core::ProfileScope scope(Profiler, "Fudo Wind Step");
            Wind->Step();
            StepsUntilWind = WindStepInterval;
        }
        --StepsUntilWind;
    }
}

core::ValidationResult World::Enqueue(const terrain::EditCommand& command)
{
    if (Terrain == nullptr)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the world has no terrain");
    }
    // Checked here, since the terrain does not know which materials are registered
    const core::MaterialId material = std::visit([](const auto& edit) { return edit.Material; }, command);
    if (!Materials.IsRegistered(material))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the edit uses a material that is not registered");
    }
    return Terrain->Enqueue(command);
}

core::ValidationResult World::Enqueue(const sim::AddWaterCommand& command)
{
    if (Water == nullptr)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the world has no water");
    }
    return Water->Enqueue(command);
}

core::ValidationResult World::Enqueue(const sim::SetAmbientWindCommand& command)
{
    if (Wind == nullptr)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the world has no wind");
    }
    return Wind->Enqueue(command);
}
} // namespace fudo::world
