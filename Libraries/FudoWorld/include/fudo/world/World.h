// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <memory>
#include <span>

#include "fudo/core/base/Profiler.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/water/WaterCommand.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindCommand.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/Api.h"

namespace fudo::world
{
namespace rules
{
class WaterGroundUpdater;
class WindObstacleUpdater;
} // namespace rules

/** The most Steps of the world that one step of the wind may last (see WorldDesc::StepSeconds), e.g. over 9 hours with 30 Steps per second. */
inline constexpr int32_t MaxWindStepInterval = 1'000'000;

/**
 * @struct WaterAreaDesc
 * @brief Where the water of a world is calculated.
 *
 * The area is a rectangle of water chunks, and all of them are created with the world,
 * so the memory and the time of a step depend on the size of the area and not on how much water there is.
 * Water does not flow out of the area, as if there were a wall around it.
 *
 * @note The default area is intentionally empty, so a WaterAreaDesc whose values were never set fails World::Create.
 */
struct WaterAreaDesc
{
    /** The first and last chunks of the area, both included, in the chunks of sim::WaterDesc::Space. */
    core::ColumnChunkCoord MinChunk{ 0, 0 };
    core::ColumnChunkCoord MaxChunk{ -1, -1 };

    /**
     * The lowest height of the ground (m), within sim::MaxGroundHeight.
     * It is the ground where the terrain has nothing solid above this height, e.g. where nothing was placed or everything was dug away.
     * There is no water below it, also not in a cave or a tunnel of the terrain.
     */
    float FloorHeight = 0.0f;
};

/**
 * @struct WindAreaDesc
 * @brief Where the wind of a world is calculated.
 *
 * The area is a box of wind chunks, and all of them are created with the world,
 * so the memory and the time of a step depend on the size of the area.
 * The cells at the sides of the area hold the ambient wind (see sim::Wind), so make it a little larger than the place to watch.
 *
 * @note The default area is intentionally empty, so a WindAreaDesc whose values were never set fails World::Create.
 */
struct WindAreaDesc
{
    /** The first and last chunks of the area, both included, in the chunks of sim::WindDesc::Space. */
    core::ChunkCoord MinChunk{ 0, 0, 0 };
    core::ChunkCoord MaxChunk{ -1, -1, -1 };
};

/**
 * @struct WorldDesc
 * @brief The settings of a world.
 *
 * The host converts them from its own data (e.g. UE settings and DataTables).
 * The materials and descs it points to only have to be valid during World::Create.
 */
struct WorldDesc
{
    /**
     * The material of cells where nothing has been placed. Its Id must be core::EmptyMaterialId.
     * Given apart from the other materials, because every world needs it (see core::MaterialRegistry::Create).
     */
    core::MaterialDef EmptyMaterial;

    /** The other materials. */
    std::span<const core::MaterialDef> Materials;

    /** The terrain, or nullptr for a world without terrain. */
    const terrain::TerrainDesc* Terrain = nullptr;

    /**
     * The cells that the terrain starts with, as terrain::Serialize wrote them, or empty for a terrain without any.
     * Only used if Terrain is given. Like the descs, it only has to be valid during World::Create.
     */
    std::span<const std::byte> TerrainData;

    /**
     * The time that one Step advances (s). Only used, and only checked to be more than 0, if the world has water or wind.
     * The water advances at every Step, so its StepSeconds must be the same.
     * The wind may advance less often, as its cost grows fast with its cells:
     * its StepSeconds must be this times a whole number up to MaxWindStepInterval, and it advances once every that many Steps
     * (e.g. with 1/30 here and 0.5 for the wind, at the first Step and every 15 Steps after).
     */
    double StepSeconds = 0.0;

    /**
     * The water on the surface, or nullptr for a world without water.
     * With a terrain too, the terrain is the ground of the water, and Space.CellSize must not be smaller than the terrain's.
     * The water also flows through the open spaces in the terrain, e.g. under a bridge or in a tunnel.
     * The same size is best: with larger columns, a ditch or a tunnel narrower than a column may carry no water.
     *
     * @note When the terrain changes, the ground under each whole water chunk that it touches is calculated again.
     *       So with larger columns, the cost of an edit grows with the square of the size ratio.
     */
    const sim::WaterDesc* Water = nullptr;

    /** Only used if Water is given. */
    WaterAreaDesc WaterArea;

    /**
     * The wind, or nullptr for a world without wind.
     * With a terrain too, the terrain blocks the wind, and Space.CellSize must not be smaller than the terrain's.
     * Its StepSeconds must be StepSeconds of the world times a whole number (see StepSeconds).
     *
     * @note When the terrain changes, how much of each wind cell over it is solid is calculated again from the terrain cells in it.
     *       So with larger wind cells, an edit costs about as much as the terrain chunks it touches, or a whole wind cell if that is larger.
     */
    const sim::WindDesc* Wind = nullptr;

    /** Only used if Wind is given. */
    WindAreaDesc WindArea;

    /**
     * The acceleration of gravity (m/s^2), pulling down along -Z. One value for every module that uses it, so they agree.
     * Only used, and only checked to be more than 0, if a module that uses it is given (for now, the water).
     */
    double Gravity = 0.0;

    /**
     * Told where the time of each Step goes: the whole Step, each module, and the parts of the water and the wind.
     * Nothing is told by default.
     *
     * @warning Unlike the rest of the desc, the world keeps it: its functions and Context must stay valid while the world exists.
     */
    core::Profiler Profiler;
};

// Only the functions implemented in the .cpp file are exported, not the whole class:
// exporting the class would also export its members' types (MaterialRegistry, std::unique_ptr),
// which MSVC warns about (C4251). The inline functions are compiled where they are used.

/**
 * @class World
 * @brief The entry point for a host (the UE adapter, tests, ...).
 *
 * Builds a world from the modules the host asks for, advances it one fixed step at a time,
 * and is the only way for the host to edit it.
 *
 * - Modules are optional. A module whose desc is not given is not created (e.g. a world without terrain).
 * - The modules do not know each other. The world passes the changes of one to another if it has both
 *   (e.g. the shape of the terrain to the water, so water flows into a hole that was dug).
 * - Edits go through the world (Enqueue), so they are checked in one place
 *   (e.g. that a material is registered) before they are queued.
 *   The modules are given out read-only (GetTerrain, GetWater and GetWind return const pointers).
 * - Each module is kept at a fixed address, so a pointer to a module stays valid when the world is moved
 *   (e.g. out of the Result that Create returns): the module moves to the destination with the world.
 *
 * Usage:
 * @code
 * fudo::core::Result<fudo::world::World> world = fudo::world::World::Create(desc);
 * if (world->Enqueue(fudo::terrain::SetMaterialCommand{ cell, stoneId }).HasError()) { ... }
 * world->Step();   // Once per fixed time step
 *
 * const fudo::core::ChangeReadResult result =
 *     world->GetTerrain()->ForEachChangedChunk(lastSeen, [&](const TerrainChunkChange& change) { ... });
 * if (result.NeedsFullRebuild)
 * {
 *     // Rebuild everything from the current state of the terrain (e.g. GetChunkView for every chunk)
 * }
 * lastSeen = result.Revision;
 * @endcode
 *
 * @warning A pointer to a module is invalidated when the world that owns the module is destroyed,
 *          or when another world is move-assigned to it (the module it had is released). See GetTerrain.
 */
class World
{
  public:
    /**
     * Registers the materials and creates the modules that desc asks for.
     * Fails with the first error found: the error of MaterialRegistry::Create / Register or of a module's Create,
     * ErrorCode::InvalidData if TerrainData cannot be used (see terrain::Deserialize),
     * or ErrorCode::InvalidArgument if WaterArea is empty or outside the range of the coordinates,
     * if its FloorHeight is outside the limit, or if the water is finer than the terrain,
     * and the same for WindArea and the wind,
     * or if StepSeconds is not more than 0 with water or wind, or the StepSeconds of the water or the wind does not fit it.
     */
    [[nodiscard]] FUDO_WORLD_API static core::Result<World> Create(const WorldDesc& desc);

  public:
    // Move-only. The modules stay at the same addresses when the world is moved, and move to the destination.
    // Defined in the .cpp file, where the rules are complete types.
    World(const World&) = delete;
    FUDO_WORLD_API World(World&&) noexcept;
    FUDO_WORLD_API ~World();

  private:
    World(core::MaterialRegistry&& materials, std::unique_ptr<terrain::Terrain> terrainModule, std::unique_ptr<sim::Water> waterModule,
        std::unique_ptr<sim::Wind> windModule, std::unique_ptr<rules::WaterGroundUpdater> waterGroundUpdater,
        std::unique_ptr<rules::WindObstacleUpdater> windObstacleUpdater, int32_t windStepInterval, const core::Profiler& profiler);

  public:
    // Move assignment releases the modules the destination had.
    World& operator=(const World&) = delete;
    FUDO_WORLD_API World& operator=(World&&) noexcept;

  public:
    /**
     * Advances the world by one fixed time step:
     * applies the queued terrain edits, gives the new shape of the terrain to the water and the wind,
     * then advances the water, and the wind if this is one of its Steps.
     *
     * @note The host calls Step once per WorldDesc::StepSeconds.
     *       The wind advances at the first Step and then once every few Steps (see WorldDesc::StepSeconds),
     *       and keeps the wind of its last advance in between. A command of the wind is applied when it next advances.
     */
    FUDO_WORLD_API void Step();

    // --- Editing ---

    /**
     * Queues a terrain edit for the next Step.
     * Fails with ErrorCode::InvalidArgument if the world has no terrain,
     * if the edit uses a material that is not registered, or with the error of terrain::Terrain::Enqueue.
     * Nothing is queued then.
     */
    [[nodiscard]] FUDO_WORLD_API core::ValidationResult Enqueue(const terrain::EditCommand& command);

    /**
     * Queues a change of the water (e.g. water to add, or a source or a drain to place) for the next Step, after the terrain edits of that step.
     * Fails with ErrorCode::InvalidArgument if the world has no water, or with the error of sim::Water::Enqueue
     * (e.g. ErrorCode::OutOfRange for a position outside the area of the water). Nothing is queued then.
     */
    [[nodiscard]] FUDO_WORLD_API core::ValidationResult Enqueue(const sim::WaterCommand& command);

    /**
     * Queues a change of the wind (e.g. the ambient wind, or a force to place) for the next Step.
     * Fails with ErrorCode::InvalidArgument if the world has no wind, or with the error of sim::Wind::Enqueue. Nothing is queued then.
     */
    [[nodiscard]] FUDO_WORLD_API core::ValidationResult Enqueue(const sim::WindCommand& command);

    // --- Reading ---

    [[nodiscard]] const core::MaterialRegistry& GetMaterials() const { return Materials; }

    /**
     * The terrain, or nullptr if the world has none.
     * The pointer stays valid while a world owns this terrain: moving the world (construction or assignment)
     * passes the terrain to the destination, and the pointer then depends on the destination's lifetime.
     *
     * @warning The pointer is invalidated when the owning world is destroyed,
     *          or when another world is move-assigned to it (the terrain it had is released).
     */
    [[nodiscard]] const terrain::Terrain* GetTerrain() const { return Terrain.get(); }

    /**
     * The water, or nullptr if the world has none.
     *
     * @warning The pointer is valid as long as one from GetTerrain.
     */
    [[nodiscard]] const sim::Water* GetWater() const { return Water.get(); }

    /**
     * The wind, or nullptr if the world has none.
     *
     * @warning The pointer is valid as long as one from GetTerrain.
     */
    [[nodiscard]] const sim::Wind* GetWind() const { return Wind.get(); }

  private:
    core::MaterialRegistry Materials;

    /** On the heap, so its address does not change when the world is moved. nullptr if the world has no terrain. */
    std::unique_ptr<terrain::Terrain> Terrain;

    /** On the heap for the same reason. nullptr if the world has no water. */
    std::unique_ptr<sim::Water> Water;

    /** On the heap for the same reason. nullptr if the world has no wind. */
    std::unique_ptr<sim::Wind> Wind;

    // The coupling rules. Each is nullptr unless the world has both of its modules.

    /** Keeps the ground of the water in step with the terrain. */
    std::unique_ptr<rules::WaterGroundUpdater> WaterGroundUpdater;

    /** Keeps how much of each wind cell is solid in step with the terrain. */
    std::unique_ptr<rules::WindObstacleUpdater> WindObstacleUpdater;

  private:
    /** From WorldDesc::Profiler. The modules have copies of it. */
    core::Profiler Profiler;

    /** The wind advances once every this many Steps (WindDesc::StepSeconds / WorldDesc::StepSeconds). 1 without wind. */
    int32_t WindStepInterval = 1;

    /** The Steps left before the wind advances again. 0 means at the next Step. */
    int32_t StepsUntilWind = 0;
};
} // namespace fudo::world
