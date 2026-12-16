// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/world/World.h"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

#include "fudo/core/CellBox.h"
#include "fudo/core/ColumnSpace.h"
#include "rules/WaterGroundUpdater.h"

namespace fudo::world
{
namespace
{
// A new kind of terrain::EditCommand needs an overload of CheckTerrainEdit, or EnqueueTerrainEdit fails to compile

core::ValidationResult CheckMaterial(const core::MaterialRegistry& materials, core::MaterialId material)
{
    if (!materials.IsRegistered(material))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the edit uses a material that is not registered");
    }
    return core::MakeSuccess();
}

/** Checks one kind of terrain edit before it is queued. */
core::ValidationResult CheckTerrainEdit(const core::MaterialRegistry& materials, const terrain::SetMaterialCommand& command)
{
    return CheckMaterial(materials, command.Material);
}

/** Rejects an empty box too: it would change nothing, so it is more likely a mistake than intended. */
core::ValidationResult CheckTerrainEdit(const core::MaterialRegistry& materials, const terrain::FillBoxCommand& command)
{
    if (core::IsEmpty(command.Box))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the box of the edit has Min above Max on an axis");
    }
    return CheckMaterial(materials, command.Material);
}

/** Whether every column of the chunk has coordinates that fit in int32_t. */
bool IsChunkInRange(const core::ColumnSpace& space, const core::ColumnChunkCoord& chunk)
{
    const int32_t first = INT32_MIN >> space.ChunkShift;
    const int32_t last = INT32_MAX >> space.ChunkShift;
    return chunk.X >= first && chunk.X <= last && chunk.Y >= first && chunk.Y <= last;
}

/** Creates the water with every chunk of the area, on a flat ground at the floor of the area. */
core::Result<sim::Water> CreateWater(const sim::WaterDesc& desc, const WaterAreaDesc& area)
{
    core::Result<sim::Water> water = sim::Water::Create(desc);
    if (water.HasError())
    {
        return water;
    }
    if (area.MinChunk.X > area.MaxChunk.X || area.MinChunk.Y > area.MaxChunk.Y)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the WaterAreaDesc has MinChunk above MaxChunk on an axis");
    }
    if (!IsChunkInRange(desc.Space, area.MinChunk) || !IsChunkInRange(desc.Space, area.MaxChunk))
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
        core::Result<terrain::Terrain> created = terrain::Terrain::Create(*desc.Terrain);
        if (created.HasError())
        {
            return core::Unexpected{ created.GetError() };
        }
        terrainModule = std::make_unique<terrain::Terrain>(std::move(*created));
    }

    std::unique_ptr<sim::Water> waterModule;
    if (desc.Water != nullptr)
    {
        core::Result<sim::Water> created = CreateWater(*desc.Water, desc.WaterArea);
        if (created.HasError())
        {
            return core::Unexpected{ created.GetError() };
        }
        waterModule = std::make_unique<sim::Water>(std::move(*created));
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

    return World(std::move(*materials), std::move(terrainModule), std::move(waterModule), std::move(waterGroundUpdater));
}

World::World(core::MaterialRegistry&& materials, std::unique_ptr<terrain::Terrain> terrainModule, std::unique_ptr<sim::Water> waterModule,
    std::unique_ptr<rules::WaterGroundUpdater> waterGroundUpdater)
    : Materials(std::move(materials))
    , Terrain(std::move(terrainModule))
    , Water(std::move(waterModule))
    , WaterGroundUpdater(std::move(waterGroundUpdater))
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

    // 3. Advance the simulations
    if (Water != nullptr)
    {
        Water->Step();
    }
}

core::ValidationResult World::EnqueueTerrainEdit(const terrain::EditCommand& command)
{
    if (Terrain == nullptr)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the world has no terrain");
    }
    if (const core::ValidationResult valid = std::visit([this](const auto& edit) { return CheckTerrainEdit(Materials, edit); }, command);
        valid.HasError())
    {
        return valid;
    }

    Terrain->Enqueue(command);
    return core::MakeSuccess();
}

core::ValidationResult World::EnqueueAddWater(const sim::AddWaterCommand& command)
{
    if (Water == nullptr)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the world has no water");
    }
    return Water->Enqueue(command);
}
} // namespace fudo::world
