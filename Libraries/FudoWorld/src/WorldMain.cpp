// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/world/World.h"

#include <utility>
#include <variant>

#include "fudo/core/CellBox.h"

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
} // namespace

core::Result<World> World::Create(const WorldDesc& desc)
{
    if (desc.MaterialCount < 0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WorldDesc::MaterialCount must not be negative");
    }
    if (desc.MaterialCount > 0 && desc.Materials == nullptr)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WorldDesc::Materials must not be null when MaterialCount is positive");
    }

    core::Result<core::MaterialRegistry> materials = core::MaterialRegistry::Create(desc.EmptyMaterial);
    if (materials.HasError())
    {
        return core::Unexpected{ materials.GetError() };
    }
    for (int32_t i = 0; i < desc.MaterialCount; ++i)
    {
        if (const core::ValidationResult registered = materials->Register(desc.Materials[i]); registered.HasError())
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

    return World(std::move(*materials), std::move(terrainModule));
}

World::World(core::MaterialRegistry&& materials, std::unique_ptr<terrain::Terrain> terrainModule)
    : Materials(std::move(materials))
    , Terrain(std::move(terrainModule))
{
}

void World::Step()
{
    // 1. Apply the edits queued since the last step
    if (Terrain != nullptr)
    {
        Terrain->ApplyCommands();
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
} // namespace fudo::world
