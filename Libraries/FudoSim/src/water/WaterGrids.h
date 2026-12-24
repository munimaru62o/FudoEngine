// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "ChunkActivity.h"
#include "WaterFlow.h"
#include "fudo/core/grid/ChunkNeighborReader.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"

namespace fudo::sim::water
{
using FloatGrid = core::DenseChunkedGrid<float, core::ColumnSpace>;
using ChunkReader = core::ChunkNeighborReader<float, core::ColumnSpace>;

/**
 * @struct WaterGrids
 * @brief The top layer of the water, with one value per column in each grid.
 *
 * Every grid has the same chunks, created in the same order, so the i-th chunk is the same one in all of them.
 */
struct WaterGrids
{
    explicit WaterGrids(const core::ColumnSpace& space)
        : GroundHeights(space)
        , Depths(space)
        , FlowsX(space)
        , FlowsY(space)
        , OutflowScales(space)
    {
    }

    /** The height of the ground (m). */
    FloatGrid GroundHeights;

    /** The depth of the water (m). Never below 0. */
    FloatGrid Depths;

    /**
     * The flow from the column to the next one along +X (m^3/s). Negative if the water flows the other way.
     * The flow on the column's other side belongs to the column before it, so each side between two columns has one flow.
     */
    FloatGrid FlowsX;

    /** The same along +Y. */
    FloatGrid FlowsY;

    /** The part of the flows out of the column that its water is enough for (0 to 1). Only used during a Step. */
    FloatGrid OutflowScales;

    /** One for each chunk. TopWater::UpdateFlows updates them. */
    std::vector<ChunkActivity> Activities;

    [[nodiscard]] const ChunkActivity& GetActivity(int32_t chunk) const { return Activities[static_cast<std::size_t>(chunk)]; }
};

/** The flow from a column of the i-th chunk to the next one along an axis. */
[[nodiscard]] inline float& GetGridFlow(WaterGrids& grids, int32_t axis, int32_t chunk, int32_t column)
{
    FloatGrid& flows = axis == core::AxisX ? grids.FlowsX : grids.FlowsY;
    return flows.GetChunkData(chunk)[static_cast<std::size_t>(column)];
}

/** The flows on the sides of a column. Nothing flows through the edge of the water. */
[[nodiscard]] inline ColumnFlows GetColumnFlows(const ChunkReader& flowsX, const ChunkReader& flowsY, const core::ColumnCoord& local)
{
    const float* fromBeforeX = flowsX.TryGetBefore(local, core::AxisX);
    const float* fromBeforeY = flowsY.TryGetBefore(local, core::AxisY);
    return ColumnFlows{
        fromBeforeX != nullptr ? *fromBeforeX : 0.0f,
        fromBeforeY != nullptr ? *fromBeforeY : 0.0f,
        flowsX.Get(local),
        flowsY.Get(local),
    };
}
} // namespace fudo::sim::water
