// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "Fakes/ProfilerSpy.h"
#include "Support/Gravity.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindVelocity.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

using fudo::core::ChunkCoord;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnSpace;
using fudo::core::EmptyMaterialId;
using fudo::core::GridSpace;
using fudo::core::MaterialDef;
using fudo::sim::WaterDesc;
using fudo::sim::WindDesc;
using fudo::sim::WindVelocity;
using fudo::terrain::TerrainDesc;
using fudo::tests::EarthGravity;
using fudo::tests::ProfilerSpy;
using fudo::world::WaterAreaDesc;
using fudo::world::WindAreaDesc;
using fudo::world::World;
using fudo::world::WorldDesc;

namespace
{
constexpr double StepSeconds = 1.0 / 30.0;

/** The wind advances at every second Step. */
constexpr int32_t WindStepInterval = 2;

constexpr TerrainDesc TerrainSettings{ GridSpace{ 0.5, 2 }, 64 };
constexpr WaterDesc WaterSettings{ ColumnSpace{ 0.5, 2 }, StepSeconds, 1.0, 0.5 };
constexpr WindDesc WindSettings{ GridSpace{ 1.0, 2 }, StepSeconds* WindStepInterval, 4, WindVelocity{} };

/** The parts of a Step whose world has terrain and water, up to the wind. */
const std::vector<std::string> StepWithoutWind = {
    "+Fudo World Step",
    "+Fudo Terrain Edits",
    "-Fudo Terrain Edits",
    "+Fudo Water Ground",
    "-Fudo Water Ground",
    "+Fudo Wind Obstacles",
    "-Fudo Wind Obstacles",
    "+Fudo Water Step",
    "+Fudo Water Flows",
    "-Fudo Water Flows",
    "+Fudo Water Move",
    "-Fudo Water Move",
    "-Fudo Water Step",
    "-Fudo World Step",
};

/** The parts of the wind, which come right before the end of the Step on the Steps that advance it. */
const std::vector<std::string> WindStep = {
    "+Fudo Wind Step",
    "+Fudo Wind Advect",
    "-Fudo Wind Advect",
    "+Fudo Wind Divergences",
    "-Fudo Wind Divergences",
    "+Fudo Wind Pressure",
    "-Fudo Wind Pressure",
    "+Fudo Wind Velocities",
    "-Fudo Wind Velocities",
    "-Fudo Wind Step",
};

std::vector<std::string> MakeStepWithWind()
{
    std::vector<std::string> events = StepWithoutWind;
    events.insert(events.end() - 1, WindStep.begin(), WindStep.end());
    return events;
}
} // namespace

TEST_CASE("A world tells its profiler the parts of each Step, and the wind only on its Steps", "[world][profiler]")
{
    ProfilerSpy spy;
    WorldDesc desc;
    desc.EmptyMaterial = MaterialDef{ EmptyMaterialId, "Air", false };
    desc.Terrain = &TerrainSettings;
    desc.StepSeconds = StepSeconds;
    desc.Water = &WaterSettings;
    desc.WaterArea = WaterAreaDesc{ ColumnChunkCoord{ 0, 0 }, ColumnChunkCoord{ 0, 0 }, 0.0f };
    desc.Wind = &WindSettings;
    desc.WindArea = WindAreaDesc{ ChunkCoord{ 0, 0, 0 }, ChunkCoord{ 0, 0, 0 } };
    desc.Gravity = EarthGravity;
    desc.Profiler = spy.GetProfiler();
    fudo::core::Result<World> created = World::Create(desc);
    REQUIRE(created.HasValue());
    // Moved out of the Result like a host does, so the modules keep the profiler after the move
    World world = std::move(*created);

    world.Step();
    CHECK(spy.GetEvents() == MakeStepWithWind());
    spy.Clear();
    world.Step();
    CHECK(spy.GetEvents() == StepWithoutWind);
    CHECK(spy.GetOpenCount() == 0);
    CHECK(spy.GetUnmatchedEndCount() == 0);
}

TEST_CASE("A world without a profiler steps as before", "[world][profiler]")
{
    WorldDesc desc;
    desc.EmptyMaterial = MaterialDef{ EmptyMaterialId, "Air", false };
    desc.StepSeconds = StepSeconds;
    desc.Wind = &WindSettings;
    desc.WindArea = WindAreaDesc{ ChunkCoord{ 0, 0, 0 }, ChunkCoord{ 0, 0, 0 } };
    fudo::core::Result<World> world = World::Create(desc);
    REQUIRE(world.HasValue());
    world->Step();
    CHECK(world->GetWind()->GetChunkCount() == 1);
}
