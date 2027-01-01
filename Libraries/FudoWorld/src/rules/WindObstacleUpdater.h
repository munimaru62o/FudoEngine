// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <vector>

#include "fudo/core/base/Result.h"
#include "fudo/core/grid/CellBoxLayout.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/wind/Wind.h"
#include "fudo/wind/WindObstacle.h"

namespace fudo::world::rules
{
/**
 * @class WindObstacleUpdater
 * @brief The coupling rule that gives the shape of the terrain to the wind,
 *        as how much of each wind cell is solid and how open each of its faces is.
 *
 * The terrain finds how much of a box of its cells is solid (Terrain::GetSolidShare),
 * and how much of it is blocked when seen through along an axis (Terrain::GetBlockedShare).
 * This class decides which wind cells have to be calculated again, and which boxes of terrain cells to ask about:
 * - The solid share of a wind cell is that of the terrain cells in it.
 *   A wind cell covers whole terrain cells, since it is not smaller than them and both sizes are powers of two.
 * - A face toward + is seen through the half of the wind cell next to it and the half of the next wind cell
 *   (the whole of both when a wind cell is as large as a terrain cell),
 *   so a wall thinner than a wind cell closes the faces next to it, and a cell filled less than halfway from below leaves its top face open.
 *
 * It keeps no pointers to the modules. The world gives them to each Update.
 */
class WindObstacleUpdater
{
  public:
    /**
     * Fails with ErrorCode::InvalidArgument if the wind is finer than the terrain,
     * or if the cells of the wind, with one cell beyond them toward +X, +Y and +Z, reach outside the range of the terrain's cell coordinates.
     *
     * @param terrainSpace Must have passed Validate().
     * @param windSpace    Must have passed Validate().
     * @param windCells    The cells of the wind (wind::WindDesc::Cells), which must all be open still.
     */
    [[nodiscard]] static core::Result<WindObstacleUpdater> Create(
        const core::GridSpace& terrainSpace, const core::GridSpace& windSpace, const core::CellBox& windCells);

  public:
    // Move-only like the modules, with noexcept moves so the rule can be stored in a Result
    WindObstacleUpdater(const WindObstacleUpdater&) = delete;
    WindObstacleUpdater(WindObstacleUpdater&&) noexcept = default;
    ~WindObstacleUpdater() = default;

  private:
    WindObstacleUpdater(const core::GridSpace& terrainSpace, const core::GridSpace& windSpace, const core::CellBox& windCells);

  public:
    WindObstacleUpdater& operator=(const WindObstacleUpdater&) = delete;
    WindObstacleUpdater& operator=(WindObstacleUpdater&&) noexcept = default;

  public:
    /**
     * Gives the wind how solid its cells are and how open their faces are,
     * for the cells and faces over the terrain that changed since the last call.
     * The modules must be the same ones at every call.
     */
    void Update(const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, wind::Wind& wind);

  private:
    /** Notes the wind cells over a terrain chunk, and the cells before them, whose faces toward + reach into it. */
    void NoteWindCellsOver(const core::ChunkCoord& terrainChunk);

    /** Notes wind cells whose obstacles have to be calculated again, once per cell. The cells must be in the wind. */
    void NoteWindCells(const core::CellBox& windCells);

    /** Forgets the noted wind cells. */
    void ClearNotedWindCells();

    [[nodiscard]] wind::WindObstacle CalculateObstacle(
        const core::CellCoord& windCell, const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials) const;

  private:
    core::GridSpace TerrainSpace;
    core::GridSpace WindSpace;

    /** The cells of the wind. */
    core::CellBoxLayout WindLayout;

    /** The revision of the terrain at the last Update. */
    uint64_t LastSeenRevision = 0;

    // Only used during an Update. Kept as members, so their capacity is reused from step to step.

    /** The wind cells to calculate again, in the order they were noted. */
    std::vector<core::CellCoord> ChangedWindCells;

    /** Whether each cell of the wind is in ChangedWindCells: the cells over terrain chunks next to each other overlap. */
    std::vector<std::uint8_t> IsWindCellChanged;
};
} // namespace fudo::world::rules
