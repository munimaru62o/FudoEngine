// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <variant>

#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/terrain/TerrainCell.h"

namespace fudo::terrain
{
/**
 * @struct SetMaterialCommand
 * @brief Sets the material of one cell, and how much of the cell it fills.
 *
 * Digging is setting EmptyMaterialId, and placing is setting any other material.
 * The cell is made valid when the command is applied (MakeTerrainCell):
 * EmptyMaterialId leaves Fill 0, and a Fill of 0 digs the cell.
 */
struct SetMaterialCommand
{
    core::CellCoord Cell;
    core::MaterialId Material;

    /** See TerrainCell::Fill. */
    uint8_t Fill = FullFill;
};

/**
 * @struct FillBoxCommand
 * @brief Sets the material of every cell in a box (both ends included), and how much of each cell it fills.
 *
 * Like SetMaterialCommand, filling with EmptyMaterialId or a Fill of 0 digs the box.
 * An empty box (Min above Max on an axis) is rejected when the command is queued.
 *
 * @note The command itself is small, but applying it writes every cell of the box
 *       and creates the chunks the box covers (except when digging),
 *       so its cost and memory grow with the size of the box.
 */
struct FillBoxCommand
{
    core::CellBox Box;
    core::MaterialId Material;

    /** See TerrainCell::Fill. Every cell of the box gets the same fill. */
    uint8_t Fill = FullFill;
};

/**
 * Every kind of edit command of the terrain.
 * They are queued with Terrain::Enqueue (or World::Enqueue) and applied at the next step boundary.
 * Commands are plain data (what to change). Terrain decides how to apply them.
 *
 * @note A new kind is added as another alternative,
 *       and Terrain fails to compile until it can apply it (it applies the commands with std::visit).
 */
using EditCommand = std::variant<SetMaterialCommand, FillBoxCommand>;
} // namespace fudo::terrain
