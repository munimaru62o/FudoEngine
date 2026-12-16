// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <unordered_set>
#include <vector>

#include "fudo/core/ColumnSpace.h"
#include "fudo/core/Coord.h"
#include "fudo/core/GridSpace.h"
#include "fudo/core/Material.h"
#include "fudo/core/Result.h"
#include "fudo/sim/water/Water.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

namespace fudo::world::rules
{
/**
 * @class WaterGroundUpdater
 * @brief The coupling rule that gives the shape of the terrain to the water, as the height of the ground in each column.
 *
 * The terrain finds the ground (Terrain::FindGroundHeight). This class decides where it has to be found again,
 * and turns it into the ground of the water columns. WaterAreaDesc::FloorHeight is the ground where the terrain has none above that height.
 * If the water is coarser than the terrain, a water column contains several columns of cells, and the highest of them counts.
 * So water never leaks through a wall thinner than a water column, but a ditch narrower than one may carry no water.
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
    // (Some standard libraries do not mark unordered_set's move noexcept, because it may allocate.
    // The core is built without exceptions, so an allocation failure stops the program either way.)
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
     * Gives the water the new ground heights of its chunks over the terrain that changed since the last call.
     * The modules must be the same ones at every call.
     */
    void Update(const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, sim::Water& water);

  private:
    /** Notes the water chunks of the area over a terrain chunk. */
    void NoteTerrainChunk(const core::ChunkCoord& chunk);

    /** Notes every water chunk of the area. */
    void NoteEverything();

    /** Notes a water chunk whose ground has to be calculated again, once per chunk. */
    void NoteWaterChunk(const core::ColumnChunkCoord& chunk);

    /** Fills GroundHeights with the heights of a water chunk. */
    void CalculateGroundHeights(
        const core::ColumnChunkCoord& waterChunk, const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials);

  private:
    core::GridSpace TerrainSpace;
    core::ColumnSpace WaterSpace;
    WaterAreaDesc Area;

    /** A water column is 2^ColumnShift terrain cells wide. */
    int32_t ColumnShift;

    /** The revision of the terrain at the last Update. */
    uint64_t LastSeenRevision = 0;

    // Only used during an Update. Kept as members, so their capacity is reused from step to step.

    /** The water chunks to calculate again, in the order they were noted. */
    std::vector<core::ColumnChunkCoord> ChangedWaterChunks;

    /** The same chunks, to tell quickly whether a chunk is already in ChangedWaterChunks. */
    std::unordered_set<core::ColumnChunkCoord, core::detail::ChunkCoordHash> ChangedWaterChunkSet;

    /** The ground heights of one water chunk, in the order of LocalToIndex. */
    std::vector<float> GroundHeights;
};
} // namespace fudo::world::rules
