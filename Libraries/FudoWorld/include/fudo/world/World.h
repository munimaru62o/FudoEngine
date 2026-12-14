// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <memory>

#include "fudo/core/Material.h"
#include "fudo/core/Result.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/Api.h"

namespace fudo::world
{
/**
 * @struct WorldDesc
 * @brief The settings of a world.
 *
 * The host converts them from its own data (e.g. UE settings and DataTables).
 * The arrays and descs it points to only have to be valid during World::Create.
 */
struct WorldDesc
{
    /**
     * The material of cells where nothing has been placed. Its Id must be core::EmptyMaterialId.
     * Given apart from the other materials, because every world needs it (see core::MaterialRegistry::Create).
     */
    core::MaterialDef EmptyMaterial;

    /** The other materials (MaterialCount of them). */
    const core::MaterialDef* Materials = nullptr;

    int32_t MaterialCount = 0;

    /** The terrain, or nullptr for a world without terrain. */
    const terrain::TerrainDesc* Terrain = nullptr;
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
 * - Edits go through the world (EnqueueTerrainEdit), so they are checked in one place
 *   (e.g. that a material is registered) before they are queued.
 *   The modules are given out read-only (GetTerrain returns a const pointer).
 * - Each module is kept at a fixed address, so a pointer from GetTerrain stays valid when the world is moved
 *   (e.g. out of the Result that Create returns): the module moves to the destination with the world.
 *
 * Usage:
 * @code
 * fudo::core::Result<fudo::world::World> world = fudo::world::World::Create(desc);
 * if (world->EnqueueTerrainEdit(fudo::terrain::SetMaterialCommand{ cell, stoneId }).HasError()) { ... }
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
     * Fails with the first error found: ErrorCode::InvalidArgument for a negative MaterialCount
     * or a null Materials with a positive MaterialCount, or the error of MaterialRegistry::Create / Register
     * or of a module's Create.
     */
    [[nodiscard]] FUDO_WORLD_API static core::Result<World> Create(const WorldDesc& desc);

  public:
    // Move-only. The modules stay at the same addresses when the world is moved, and move to the destination.
    World(const World&) = delete;
    World(World&&) noexcept = default;
    ~World() = default;

  private:
    World(core::MaterialRegistry&& materials, std::unique_ptr<terrain::Terrain> terrainModule);

  public:
    // Move assignment releases the modules the destination had.
    World& operator=(const World&) = delete;
    World& operator=(World&&) noexcept = default;

  public:
    /** Advances the world by one fixed time step. For now this only applies the queued edits. */
    FUDO_WORLD_API void Step();

    // --- Editing ---

    /**
     * Queues a terrain edit for the next Step.
     * Fails with ErrorCode::InvalidArgument if the world has no terrain,
     * if the edit uses a material that is not registered,
     * or if it fills an empty box (Min above Max on an axis). Nothing is queued then.
     */
    [[nodiscard]] FUDO_WORLD_API core::ValidationResult EnqueueTerrainEdit(const terrain::EditCommand& command);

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

  private:
    core::MaterialRegistry Materials;

    /** On the heap, so its address does not change when the world is moved. nullptr if the world has no terrain. */
    std::unique_ptr<terrain::Terrain> Terrain;
};
} // namespace fudo::world
