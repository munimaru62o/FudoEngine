// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "fudo/core/base/Assert.h"
#include "fudo/core/base/Result.h"

namespace fudo::core
{
/**
 * The ID of a material, stored in each cell of the terrain.
 *
 * @note Persistent: saved with the terrain, so a material keeps its ID across versions of the game.
 */
using MaterialId = uint16_t;

/**
 * The material of a cell where nothing has been placed, because grids fill new cells with MaterialId{}.
 * Only this role is fixed. The host gives its name and properties (e.g. air, or vacuum in a game set in space).
 */
inline constexpr MaterialId EmptyMaterialId = MaterialId{};

/**
 * The largest material ID.
 *
 * @note A host that keeps IDs in a wider type checks them against this (e.g. the UE adapter, since Blueprints have no uint16).
 *       UE's ClampMax on such a property is a string, so it has to be kept in step by hand.
 */
inline constexpr MaterialId MaxMaterialId = std::numeric_limits<MaterialId>::max();

/**
 * @struct MaterialDef
 * @brief The definition of one material, given by the host.
 *
 * Properties are added when a module needs them.
 */
struct MaterialDef
{
    MaterialId Id = EmptyMaterialId;

    /** For debugging. */
    const char* Name = nullptr;

    /** A wall for fluids. */
    bool IsSolid = false;
};

/**
 * @class MaterialRegistry
 * @brief The materials shared by the modules.
 *
 * Terrain stores a MaterialId in each cell,
 * and simulations look up the properties of that material (e.g. whether it is a wall for water).
 * The core does not define any material. The host defines them as data (e.g. a UE DataTable),
 * converts them to MaterialDef and registers them.
 *
 * Usage:
 * @code
 * Result<MaterialRegistry> registry = MaterialRegistry::Create(MaterialDef{ EmptyMaterialId, "Air", false });
 * if (registry.HasError()) { ... }
 * if (registry->Register(MaterialDef{ 1, "Stone", true }).HasError()) { ... }
 *
 * const bool isSolid = registry->Get(materialId).IsSolid;
 * @endcode
 */
class MaterialRegistry
{
  private:
    /**
     * @struct Entry
     * @brief One material in the registry.
     */
    struct Entry
    {
        /** Def.Name is always null. The name is kept in Name. */
        MaterialDef Def;

        std::string Name;
        bool IsRegistered = false;
    };

  public:
    /**
     * Creates a registry with the empty material (EmptyMaterialId),
     * so Get(EmptyMaterialId) is valid in a registry made by Create.
     * Fails with ErrorCode::InvalidArgument for a null Name or an Id other than EmptyMaterialId.
     */
    [[nodiscard]] static Result<MaterialRegistry> Create(const MaterialDef& emptyMaterial);

  private:
    // Use Create, so a registry always has the empty material
    MaterialRegistry() = default;

  public:
    /**
     * Copies the definition, including the string that Name points to,
     * so the caller's string only has to be valid during the call.
     * Fails with ErrorCode::InvalidArgument for a null Name or EmptyMaterialId (it is given to Create),
     * and with ErrorCode::AlreadyExists for an ID that is already registered (the registered material is kept).
     *
     * @note Memory grows with the largest ID (up to 65,536 entries), so IDs are best given in order from 1.
     */
    [[nodiscard]] ValidationResult Register(const MaterialDef& def);

    [[nodiscard]] bool IsRegistered(MaterialId id) const { return id < Entries.size() && Entries[id].IsRegistered; }

    // Inline, because simulations may look up a material for every cell

    /**
     * Returns a copy of a material's definition, whose Name points to the registry's string.
     *
     * @warning Like a reference to an element of std::vector,
     *          Name is valid only until the registry is changed (Register, assignment, move or destruction).
     * @warning An unregistered ID is a bug (a material missing from the host's data) and is caught by FUDO_ASSERT.
     *          The empty material is returned then, so the caller can continue.
     */
    [[nodiscard]] MaterialDef Get(MaterialId id) const
    {
        FUDO_ASSERT_MSG(IsRegistered(id), "the material is not registered");
        const Entry& entry = IsRegistered(id) ? Entries[id] : Entries[EmptyMaterialId];
        MaterialDef def = entry.Def;
        def.Name = entry.Name.c_str();
        return def;
    }

  private:
    /** @param def Must be valid, and its ID unregistered. */
    void Store(const MaterialDef& def);

  private:
    /** The materials, indexed by ID. */
    std::vector<Entry> Entries;
};
} // namespace fudo::core
