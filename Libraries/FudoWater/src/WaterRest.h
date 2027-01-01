// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/Coord.h"

namespace fudo::water
{
/**
 * @class WaterRest
 * @brief Finds the chunks whose water stands still, so the steps can leave them out like dry ones. See WaterDesc::RestFlow.
 *
 * A chunk comes to rest after all flows in and into it were slow for a while.
 * It is awake again at the step after a fast one reaches it, or after WakeUp.
 *
 * All layers of a chunk rest together, since the water moves between them.
 */
class WaterRest
{
  public:
    /** @param stepSeconds The time of one step (s). More than 0. */
    explicit WaterRest(double stepSeconds);

  public:
    /** Adds the next chunk, awake. */
    void AddChunk();

    /** To be called when something other than the flows changed the water or the ground of a chunk. It can rest again after a while. */
    void WakeUp(int32_t chunk) { CalmSteps[static_cast<std::size_t>(chunk)] = 0; }

    /**
     * To be called at the start of each step. Without it, no chunk rests.
     *
     * A chunk that rests next to one that does not can still get water through the side between them, too slowly to wake it up.
     * It would pile up there, since it does not flow on. So such a chunk is also woken up from time to time.
     *
     * @param isFlowing    Called as isFlowing(chunk), for whether one of the flows that belong to the chunk was fast in the step before.
     * @param isCalculated Called as isCalculated(chunk), for whether the step before could change the water of the chunk.
     * @param getNeighbors Called as getNeighbors(chunk), for the core::ChunkNeighbors of the chunk.
     */
    void Update(core::FunctionRef<bool(int32_t)> isFlowing, core::FunctionRef<bool(int32_t)> isCalculated,
        core::FunctionRef<core::ChunkNeighbors<core::ColumnCoord::AxisCount>(int32_t)> getNeighbors);

    [[nodiscard]] bool IsResting(int32_t chunk) const { return CalmSteps[static_cast<std::size_t>(chunk)] >= StepsToRest; }

  private:
    /** How many calm steps in a row bring a chunk to rest. */
    int32_t StepsToRest = 0;

    /** How many steps a chunk can rest while its water could change. */
    int32_t MaxRestingSteps = 0;

    /** For each chunk, how many steps it was calm. While it rests, only the steps that could change its water are counted. */
    std::vector<int32_t> CalmSteps;

    /** For each chunk, the result of isFlowing. Only used during Update. */
    std::vector<bool> FlowingChunks;
};
} // namespace fudo::water
