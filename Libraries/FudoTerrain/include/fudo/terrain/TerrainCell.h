// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>

#include "fudo/core/material/Material.h"

namespace fudo::terrain
{
/** The fill of a cell that is filled up to its top. */
inline constexpr uint8_t FullFill = 255;

/**
 * @struct TerrainCell
 * @brief What is in one cell of the terrain: a material, and how much of the cell it fills.
 *
 * Fill is how high the material reaches from the bottom of the cell, from 0 (nothing) to FullFill (the whole cell),
 * so a partly filled cell has a flat top at that height (e.g. the ground on a gentle slope).
 * Readers that make surfaces from the cells (e.g. Surface Nets) may also read it as the share of the cell that is filled.
 *
 * The material is EmptyMaterialId exactly when Fill is 0 (IsValid). The terrain keeps every cell valid.
 *
 * @note The fill always starts at the bottom of the cell, so an underside (e.g. of a bridge or a ceiling) cannot be partly filled.
 */
struct TerrainCell
{
    friend bool operator==(const TerrainCell&, const TerrainCell&) = default;

    core::MaterialId Material = core::EmptyMaterialId;

    /** 0 to FullFill. */
    uint8_t Fill = 0;
};

/** Whether the material is EmptyMaterialId exactly when Fill is 0. */
[[nodiscard]] constexpr bool IsValid(const TerrainCell& cell)
{
    return (cell.Material == core::EmptyMaterialId) == (cell.Fill == 0);
}

/** A valid cell with a material and a fill: EmptyMaterialId fills nothing, and a fill of 0 leaves the cell empty. */
[[nodiscard]] constexpr TerrainCell MakeTerrainCell(core::MaterialId material, uint8_t fill)
{
    if (material == core::EmptyMaterialId || fill == 0)
    {
        return TerrainCell{};
    }
    return TerrainCell{ material, fill };
}

/** How high a fill reaches from the bottom of its cell, as a share of the cell's height (0 to 1). */
[[nodiscard]] constexpr double GetFillRatio(uint8_t fill)
{
    return static_cast<double>(fill) / FullFill;
}

/**
 * The fill that reaches a share of the cell's height from its bottom (0 to 1, and clamped to it), rounded to the nearest.
 * Any share above 0 gives at least 1, so a cell that something reaches into is not left empty. NaN gives 0.
 */
[[nodiscard]] constexpr uint8_t MakeFill(double ratio)
{
    // Written so that NaN gives 0 too
    if (!(ratio > 0.0))
    {
        return 0;
    }
    if (ratio >= 1.0)
    {
        return FullFill;
    }
    const auto fill = static_cast<uint8_t>(ratio * FullFill + 0.5);
    return fill > 0 ? fill : uint8_t{ 1 };
}
} // namespace fudo::terrain
