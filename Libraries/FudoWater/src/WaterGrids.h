// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "WaterChunkActivity.h"
#include "WaterFlow.h"
#include "fudo/core/grid/ChunkNeighborReader.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/FaceStep.h"

namespace fudo::water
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
    std::vector<WaterChunkActivity> Activities;

    /** FlowsX or FlowsY. */
    [[nodiscard]] FloatGrid& GetFlows(int32_t axis) { return axis == core::AxisX ? FlowsX : FlowsY; }
    [[nodiscard]] const FloatGrid& GetFlows(int32_t axis) const { return axis == core::AxisX ? FlowsX : FlowsY; }

    [[nodiscard]] const WaterChunkActivity& GetActivity(int32_t chunk) const { return Activities[static_cast<std::size_t>(chunk)]; }
};

// The flow from a column of the i-th chunk to the next one along an axis

[[nodiscard]] inline float GetGridFlow(const WaterGrids& grids, int32_t axis, int32_t chunk, int32_t column)
{
    return grids.GetFlows(axis).GetChunkData(chunk)[static_cast<std::size_t>(column)];
}

inline void SetGridFlow(WaterGrids& grids, int32_t axis, int32_t chunk, int32_t column, float flow)
{
    grids.GetFlows(axis).GetChunkData(chunk)[static_cast<std::size_t>(column)] = flow;
}

inline void AddGridFlow(WaterGrids& grids, int32_t axis, int32_t chunk, int32_t column, float flow)
{
    SetGridFlow(grids, axis, chunk, column, GetGridFlow(grids, axis, chunk, column) + flow);
}

/** The flow through a side of a column. 0 for nullptr, where no grid holds the flow: nothing flows through the edge of the water. */
[[nodiscard]] inline float GetFlowOrZero(const float* flow)
{
    return flow != nullptr ? *flow : 0.0f;
}

/** The flows on the sides of a column, from its position in the chunk of the readers. */
[[nodiscard]] inline ColumnFlows GetColumnFlows(const ChunkReader& flowsX, const ChunkReader& flowsY, const core::ColumnCoord& local)
{
    return ColumnFlows{
        GetFlowOrZero(flowsX.TryGetBefore(local, core::AxisX)),
        GetFlowOrZero(flowsY.TryGetBefore(local, core::AxisY)),
        flowsX.Get(local),
        flowsY.Get(local),
    };
}

/**
 * The flows on the sides of one column of the i-th chunk.
 * It looks up the chunks before it each time, so use the readers to visit the columns of a chunk.
 */
[[nodiscard]] inline ColumnFlows GetColumnFlows(const WaterGrids& grids, int32_t chunk, int32_t column)
{
    const core::ColumnSpace& space = grids.Depths.GetSpace();
    const core::ColumnCoord coord = core::ChunkToCell(space, grids.Depths.GetChunkCoord(chunk)) + core::IndexToLocal(space, column);
    const auto tryGetBefore = [&coord](const FloatGrid& flows, int32_t axis) {
        const std::optional<core::ColumnCoord> before = core::TryStep(coord, core::FaceStep{ axis, -1 });
        return before.has_value() ? flows.TryGet(*before) : nullptr;
    };
    return ColumnFlows{
        GetFlowOrZero(tryGetBefore(grids.FlowsX, core::AxisX)),
        GetFlowOrZero(tryGetBefore(grids.FlowsY, core::AxisY)),
        GetGridFlow(grids, core::AxisX, chunk, column),
        GetGridFlow(grids, core::AxisY, chunk, column),
    };
}
} // namespace fudo::water
