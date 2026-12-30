// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <cstdint>
#include <unordered_set>
#include <vector>

#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/water/WaterLayer.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

namespace fudo::world::rules
{
/**
 * A height of the terrain (m) as one that the water accepts: from WaterAreaDesc::FloorHeight to sim::MaxWaterGroundHeight.
 * The terrain can be lower or higher than that.
 */
[[nodiscard]] inline float ToWaterHeight(const WaterAreaDesc& area, double height)
{
    return static_cast<float>(std::clamp(height, static_cast<double>(area.FloorHeight), static_cast<double>(sim::MaxWaterGroundHeight)));
}

/**
 * @class WaterGroundUpdater
 * @brief The coupling rule that gives the shape of the terrain to the water: the height of the ground in each column,
 * and the open spaces under it that water can flow through (e.g. under a bridge, in a tunnel).
 *
 * The terrain finds the open spaces (Terrain::ForEachGap). This class decides where they have to be found again,
 * and turns them into the ground and the lower layers of the water columns.
 * - The highest space is open to the sky, and its floor is the ground. Each space under it is a lower layer,
 *   also one that is closed on all sides: finding out which ones water can reach would have to be done again at every edit.
 * - Nothing is below WaterAreaDesc::FloorHeight.
 *   It is the ground where the terrain has none above it, and the floor of a space that reaches below it.
 * - If the water is coarser than the terrain, a water column contains several columns of cells, and a height is closed where any of them is solid.
 *   So water never leaks through a wall thinner than a water column, but a ditch or a tunnel narrower than one may carry no water.
 *
 * It keeps no pointers to the modules. The world gives them to each Update.
 */
class WaterGroundUpdater
{
  public:
    /**
     * Fails with ErrorCode::InvalidArgument if the water is finer than the terrain,
     * or if the area reaches outside the range of the terrain's cell coordinates.
     *
     * @param terrainSpace Must have passed Validate().
     * @param waterSpace   Must have passed Validate().
     * @param area         Its chunks must exist in the water, and their ground must be at FloorHeight.
     */
    [[nodiscard]] static core::Result<WaterGroundUpdater> Create(
        const core::GridSpace& terrainSpace, const core::ColumnSpace& waterSpace, const WaterAreaDesc& area);

  public:
    // Move-only like the modules, with noexcept moves so the rule can be stored in a Result.
    // Some standard libraries do not mark that of unordered_set, but without exceptions a failed allocation stops the program either way.
    WaterGroundUpdater(const WaterGroundUpdater&) = delete;
    WaterGroundUpdater(WaterGroundUpdater&&) noexcept = default;
    ~WaterGroundUpdater() = default;

  private:
    WaterGroundUpdater(const core::GridSpace& terrainSpace, const core::ColumnSpace& waterSpace, const WaterAreaDesc& area);

  public:
    WaterGroundUpdater& operator=(const WaterGroundUpdater&) = delete;
    WaterGroundUpdater& operator=(WaterGroundUpdater&&) noexcept = default;

  public:
    /**
     * Gives the water the new ground and lower layers of its chunks over the terrain that changed since the last call.
     * The modules must be the same ones at every call.
     */
    void Update(const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, sim::Water& water);

  private:
    /** Notes the water chunks of the area over a terrain chunk. */
    void NoteWaterChunksOver(const core::ChunkCoord& terrainChunk);

    /** Notes every water chunk of the area. */
    void NoteAllWaterChunks();

    /** Notes a water chunk whose ground has to be calculated again, once per chunk. */
    void NoteWaterChunk(const core::ColumnChunkCoord& chunk);

    /** Fills GroundHeights and LowerLayers with those of a water chunk. */
    void CalculateGround(const core::ColumnChunkCoord& waterChunk, const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials);

  private:
    core::GridSpace TerrainSpace;
    core::ColumnSpace WaterSpace;
    WaterAreaDesc Area;

    /** The revision of the terrain at the last Update. */
    uint64_t LastSeenRevision = 0;

    // Only used during an Update. Kept as members, so their capacity is reused from step to step.

    /** The water chunks to calculate again, in the order they were noted. */
    std::vector<core::ColumnChunkCoord> ChangedWaterChunks;

    /** The same chunks, to tell quickly whether a chunk is already in ChangedWaterChunks. */
    std::unordered_set<core::ColumnChunkCoord, core::ChunkCoordHash> ChangedWaterChunkSet;

    /** The ground heights of one water chunk, in the order of LocalToIndex. */
    std::vector<float> GroundHeights;

    /** The lower layers of the same chunk, in the order that Water::SetGroundHeights takes them. */
    std::vector<sim::LowerWaterLayer> LowerLayers;
};
} // namespace fudo::world::rules
