// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <vector>

#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

namespace fudo::world::rules
{
/**
 * @class WindObstacleUpdater
 * @brief The coupling rule that gives the shape of the terrain to the wind, as how much of each wind cell is solid.
 *
 * The terrain finds how much of a box of its cells is solid (Terrain::GetSolidShare). This class decides which wind cells
 * have to be calculated again, and asks the terrain for the box of terrain cells in each of them.
 * A wind cell covers whole terrain cells, since it is not smaller than them and both sizes are powers of two.
 *
 * It keeps no pointers to the modules. The world gives them to each Update.
 */
class WindObstacleUpdater
{
  public:
    /**
     * Fails with ErrorCode::InvalidArgument if the wind is finer than the terrain,
     * or if the area reaches outside the range of the terrain's cell coordinates.
     *
     * @param terrainSpace Must have passed Validate().
     * @param windSpace    Must have passed Validate().
     * @param area         Its chunks must exist in the wind, with no solid cells yet.
     */
    [[nodiscard]] static core::Result<WindObstacleUpdater> Create(
        const core::GridSpace& terrainSpace, const core::GridSpace& windSpace, const WindAreaDesc& area);

  public:
    // Move-only like the modules, with noexcept moves so the rule can be stored in a Result
    WindObstacleUpdater(const WindObstacleUpdater&) = delete;
    WindObstacleUpdater(WindObstacleUpdater&&) noexcept = default;
    ~WindObstacleUpdater() = default;

  private:
    WindObstacleUpdater(const core::GridSpace& terrainSpace, const core::GridSpace& windSpace, const WindAreaDesc& area);

  public:
    WindObstacleUpdater& operator=(const WindObstacleUpdater&) = delete;
    WindObstacleUpdater& operator=(WindObstacleUpdater&&) noexcept = default;

  public:
    /**
     * Gives the wind how much of its cells is solid, for the cells over the terrain that changed since the last call.
     * The modules must be the same ones at every call.
     */
    void Update(const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, sim::Wind& wind);

  private:
    /** Notes the wind cells of the area over a terrain chunk. */
    void NoteWindCellsOver(const core::ChunkCoord& terrainChunk);

    /** Notes every wind cell of the area, one box per wind chunk. */
    void NoteAllWindCells();

    /** Calculates the solid shares of a box of wind cells, and gives them to the wind. */
    void UpdateSolidShares(
        const core::CellBox& windCells, const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, sim::Wind& wind);

  private:
    core::GridSpace TerrainSpace;
    core::GridSpace WindSpace;

    /** The wind cells of the area. */
    core::CellBox AreaCells;

    /** The revision of the terrain at the last Update. */
    uint64_t LastSeenRevision = 0;

    // Only used during an Update. Kept as members, so their capacity is reused from step to step.

    /**
     * The boxes of wind cells to calculate again.
     * Two terrain chunks in the same wind cell note the same box, and the duplicates are removed before they are calculated.
     */
    std::vector<core::CellBox> ChangedWindCells;

    /** The solid shares of one box of wind cells, along X first, then Y, then Z. */
    std::vector<float> SolidShares;
};
} // namespace fudo::world::rules
