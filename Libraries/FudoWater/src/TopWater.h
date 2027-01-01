// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <span>

#include "WaterFlow.h"
#include "WaterGrids.h"
#include "WaterRest.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"

namespace fudo::water
{
/**
 * @class TopWater
 * @brief The top layer of water: the one on the ground height of each column, open to the sky.
 *
 * Every column has it, and it is always joined to the top layers of the columns next to it,
 * so it is kept in grids, which are faster to calculate than the lists of LowerWater.
 * It is calculated as if there were no other layers, and LowerWater corrects it.
 */
class TopWater
{
  public:
    explicit TopWater(const core::ColumnSpace& space)
        : Grids(space)
    {
    }

  public:
    /** Adds a chunk without water. It must not exist, and there must be one height for each column. */
    void CreateChunk(const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights);

    /** Changes the ground of the i-th chunk. There must be one height for each column. */
    void SetGroundHeights(int32_t index, std::span<const float> groundHeights);

    // The parts of a step, in order. Each visits every column of the chunks that can have flows (see WaterChunkActivity),
    // and reads only what the parts before it wrote, so the result does not depend on the order of the chunks.

    /** Updates the flows, with the friction. Also finds which chunks the step has to calculate, from the water at its start. */
    void UpdateFlows(const WaterRest& rest, const FlowSettings& settings);
    void UpdateOutflowScales(const FlowSettings& settings);
    void LimitFlows();
    void MoveWater(const FlowSettings& settings);

    /** Whether a flow that belongs to the i-th chunk is at least minFlow (m^3/s), in either direction. */
    [[nodiscard]] bool HasFlowFrom(int32_t index, float minFlow) const;

    [[nodiscard]] WaterGrids& GetGrids() { return Grids; }
    [[nodiscard]] const WaterGrids& GetGrids() const { return Grids; }

  private:
    /** Updates WaterGrids::Activities, and sets the flows to 0 where they ended. */
    void UpdateActiveChunks(const WaterRest& rest);

  private:
    WaterGrids Grids;
};
} // namespace fudo::water
