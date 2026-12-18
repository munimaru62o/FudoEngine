// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/world/World.h"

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

    std::unique_ptr<sim::Water> waterModule;
    if (desc.Water != nullptr)
    {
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
        // Step advances both once, so they have to advance by the same time
        if (desc.Water != nullptr && desc.Water->StepSeconds != desc.Wind->StepSeconds)
        {
            return core::MakeError(core::ErrorCode::InvalidArgument, "the water and the wind must have the same StepSeconds");
        }
        core::Result<sim::Wind> created = CreateWind(*desc.Wind, desc.WindArea);
        if (created.HasError())
        {
            return core::Unexpected{ created.GetError() };
        }
        windModule = std::make_unique<sim::Wind>(std::move(*created));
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
        std::move(windObstacleUpdater));
}

World::World(core::MaterialRegistry&& materials, std::unique_ptr<terrain::Terrain> terrainModule, std::unique_ptr<sim::Water> waterModule,
    std::unique_ptr<sim::Wind> windModule, std::unique_ptr<rules::WaterGroundUpdater> waterGroundUpdater,
    std::unique_ptr<rules::WindObstacleUpdater> windObstacleUpdater)
    : Materials(std::move(materials))
    , Terrain(std::move(terrainModule))
    , Water(std::move(waterModule))
    , Wind(std::move(windModule))
    , WaterGroundUpdater(std::move(waterGroundUpdater))
    , WindObstacleUpdater(std::move(windObstacleUpdater))
{
}

World::World(World&&) noexcept = default;
World::~World() = default;
World& World::operator=(World&&) noexcept = default;

void World::Step()
{
    // 1. Apply the edits queued since the last step
    if (Terrain != nullptr)
    {
        Terrain->ApplyCommands();
    }

    // 2. Pass the changes from module to module
    if (WaterGroundUpdater != nullptr)
    {
        WaterGroundUpdater->Update(*Terrain, Materials, *Water);
    }
    if (WindObstacleUpdater != nullptr)
    {
        WindObstacleUpdater->Update(*Terrain, Materials, *Wind);
    }

    // 3. Advance the simulations
    if (Water != nullptr)
    {
        Water->Step();
    }
    if (Wind != nullptr)
    {
        Wind->Step();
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
