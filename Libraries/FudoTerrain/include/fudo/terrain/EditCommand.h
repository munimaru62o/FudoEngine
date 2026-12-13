// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <variant>

#include "fudo/core/Coord.h"
#include "fudo/core/Material.h"

namespace fudo::terrain
{
/**
 * @struct SetMaterialCommand
 * @brief Sets the material of one cell.
 *
 * Digging is setting EmptyMaterialId, and placing is setting any other material.
 */
struct SetMaterialCommand
{
    core::CellCoord Cell;
    core::MaterialId Material;
};

/**
 * Every kind of edit command of the terrain.
 * They are queued with Terrain::Enqueue (or World::EnqueueTerrainEdit) and applied at the next step boundary.
 * Commands are plain data (what to change). Terrain decides how to apply them.
 *
 * @note A new kind is added as another alternative,
 *       and Terrain fails to compile until it can apply it (it applies the commands with std::visit).
 */
using EditCommand = std::variant<SetMaterialCommand>;
} // namespace fudo::terrain
