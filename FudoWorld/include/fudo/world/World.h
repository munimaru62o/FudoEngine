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

// The entry point for a host (the UE adapter, tests, ...): builds a world from the modules the host asks for,
// advances it one fixed step at a time, and is the only way for the host to edit it.
//
// - Modules are optional. A module whose desc is not given is not created (e.g. a world without terrain).
// - Edits go through the world (EnqueueTerrainEdit), so they are checked in one place
//   (e.g. that a material is registered) before they are queued.
//   The modules are given out read-only (GetTerrain returns a const pointer).
// - Each module is kept at a fixed address, so a pointer from GetTerrain stays valid when the world is moved
//   (e.g. out of the Result that Create returns): the module moves to the destination with the world.
//   The pointer is invalidated when the world that owns the module is destroyed,
//   or when another world is move-assigned to it (the module it had is released). See GetTerrain.
//
// Usage:
//   fudo::core::Result<fudo::world::World> world = fudo::world::World::Create(desc);
//   world->EnqueueTerrainEdit(fudo::terrain::SetMaterialCommand{ cell, stoneId });
//   world->Step();   // Once per fixed time step
//
//   lastSeen = world->GetTerrain()->ForEachChangedChunk(lastSeen, [&](const TerrainChunkChange& change) { ... }).Revision;

namespace fudo::world
{
    // The settings of a world. The host converts them from its own data (e.g. UE settings and DataTables).
    struct WorldDesc
    {
        // The material of cells where nothing has been placed. Its Id must be core::EmptyMaterialId.
        // Given apart from the other materials, because every world needs it (see core::MaterialRegistry::Create).
        core::MaterialDef EmptyMaterial;

        // The other materials (pointer and count). The array only has to be valid during World::Create.
        const core::MaterialDef* Materials = nullptr;
        int32_t                  MaterialCount = 0;

        // The terrain, or nullptr for a world without terrain. Only has to be valid during World::Create.
        const terrain::TerrainDesc* Terrain = nullptr;
    };

    class FUDO_WORLD_API World
    {
    public:
        // Registers the materials and creates the modules that desc asks for.
        // Fails with the first error found: ErrorCode::InvalidArgument for a negative MaterialCount
        // or a null Materials with a positive MaterialCount, or the error of MaterialRegistry::Create / Register
        // or of a module's Create.
        [[nodiscard]] static core::Result<World> Create(const WorldDesc& desc);

        // Move-only. The modules stay at the same addresses when the world is moved, and move to the destination.
        // Move assignment releases the modules the destination had.
        World(const World&) = delete;
        World& operator=(const World&) = delete;
        World(World&&) noexcept = default;
        World& operator=(World&&) noexcept = default;
        ~World() = default;

        // Advances the world by one fixed time step. For now this only applies the queued edits.
        void Step();

        // --- Editing ---

        // Queues a terrain edit for the next Step.
        // Fails with ErrorCode::InvalidArgument if the world has no terrain,
        // or if the edit uses a material that is not registered (nothing is queued then).
        [[nodiscard]] core::ValidationResult EnqueueTerrainEdit(const terrain::EditCommand& command);

        // --- Reading ---

        [[nodiscard]] const core::MaterialRegistry& GetMaterials() const { return Materials; }

        // The terrain, or nullptr if the world has none.
        // The pointer stays valid while a world owns this terrain: moving the world (construction or assignment)
        // passes the terrain to the destination, and the pointer then depends on the destination's lifetime.
        // It is invalidated when the owning world is destroyed, or when another world is move-assigned to it
        // (the terrain it had is released).
        [[nodiscard]] const terrain::Terrain* GetTerrain() const { return Terrain.get(); }

    private:
        World(core::MaterialRegistry&& materials, std::unique_ptr<terrain::Terrain> terrainModule);

        core::MaterialRegistry Materials;

        // On the heap, so its address does not change when the world is moved. nullptr if the world has no terrain.
        std::unique_ptr<terrain::Terrain> Terrain;
    };
}
