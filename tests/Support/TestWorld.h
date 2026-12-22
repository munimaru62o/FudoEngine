// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <catch2/catch_test_macros.hpp>

#include <utility>

#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

// The materials and the start of a world, for the tests of how the modules of a world affect each other

namespace fudo::tests
{
inline constexpr core::MaterialId Stone = 1;
inline constexpr core::MaterialId Leaves = 2; // Not solid

inline constexpr core::MaterialDef WorldMaterials[] = {
    { Stone, "Stone", true },
    { Leaves, "Leaves", false },
};

/** The desc of a world with WorldMaterials. The caller adds the water or the wind. */
[[nodiscard]] inline world::WorldDesc MakeWorldDesc(const terrain::TerrainDesc* terrain, double stepSeconds)
{
    world::WorldDesc desc;
    desc.EmptyMaterial = core::MaterialDef{ core::EmptyMaterialId, "Air", false };
    desc.Materials = WorldMaterials;
    desc.Terrain = terrain;
    desc.StepSeconds = stepSeconds;
    return desc;
}

[[nodiscard]] inline world::World MakeWorld(const world::WorldDesc& desc)
{
    core::Result<world::World> world = world::World::Create(desc);
    REQUIRE(world.HasValue());
    return std::move(*world);
}
} // namespace fudo::tests
