// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <span>

#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/Coord.h"

namespace fudo::water
{
/**
 * @struct WaterChunkActivity
 * @brief What a step has to calculate in a chunk. See UpdateActivities.
 *
 * New chunks have flows until the next update. Set it to WaterChunkActivity{} too after something other than a step changed the flows.
 */
struct WaterChunkActivity
{
    /** Whether there is water in the chunk at the start of the step that does not rest. */
    bool HasActiveWater = true;

    /** Whether the flows that belong to the chunk (to the next column along +X or +Y) can be other than 0. If not, they are all 0. */
    bool HasFlows = true;

    /** Whether there can be flows on any side of its columns, also from the chunks before it. If not, its water does not change. */
    bool HasFlowsAround = true;

    // The same in the step before

    bool HadFlows = true;
    bool HadFlowsAround = true;
};

/**
 * Finds what a step has to calculate, from the water at its start.
 *
 * No water leaves a dry column, so a flow between two of them is always 0 after LimitFlow.
 * So a chunk has flows only if it or a chunk after it is wet, and leaving out the others changes no result.
 * Water that rests (see WaterRest) counts as dry here: its flows are so slow that they are left out too, which changes the result only a little.
 * Where the flows ended (HadFlows, but not HasFlows), the caller has to set them to 0, since the step before can have left some.
 *
 * @param hasActiveWater Called as hasActiveWater(chunk) for each chunk.
 * @param getNeighbors   Called as getNeighbors(chunk), for the core::ChunkNeighbors of a chunk. Not called for chunks with active water.
 */
void UpdateActivities(std::span<WaterChunkActivity> activities, core::FunctionRef<bool(int32_t)> hasActiveWater,
    core::FunctionRef<core::ChunkNeighbors<core::ColumnCoord::AxisCount>(int32_t)> getNeighbors);
} // namespace fudo::water
