// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "TopWater.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "WaterChunkActivity.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "WaterRest.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/WaterLayer.h"

namespace fudo::water
{
namespace
{
// The loops over the columns of a chunk, with one value for each column in every span.
// They have only the values, and no lookups or branches for the edges of the chunk, so the compiler can calculate several columns at once.
// A step with water everywhere takes less than half of the time that it took with a lookup of the neighbors for each column

/**
 * @struct ColumnPairs
 * @brief The ground heights and depths of the columns of a chunk, and of the next column along an axis for each of them.
 */
struct ColumnPairs
{
    std::span<const float> GroundHeights;
    std::span<const float> Depths;
    std::span<const float> NextGroundHeights;
    std::span<const float> NextDepths;
};

void UpdateColumnFlows(const ColumnPairs& columns, const FlowSettings& settings, std::span<float> flows)
{
    for (std::size_t i = 0; i < flows.size(); ++i)
    {
        const float levelDifference =
            GetLevelDifference(columns.GroundHeights[i], columns.Depths[i], columns.NextGroundHeights[i], columns.NextDepths[i]);
        flows[i] = UpdateFlow(flows[i], levelDifference, settings);
    }
}

void ApplyColumnFriction(const ColumnPairs& columns, float friction, std::span<float> flows)
{
    for (std::size_t i = 0; i < flows.size(); ++i)
    {
        const float passedDepth = GetPassedDepth(columns.GroundHeights[i], columns.Depths[i], columns.NextGroundHeights[i], columns.NextDepths[i]);
        flows[i] = GetFlowAfterFriction(flows[i], passedDepth, friction);
    }
}

void LimitColumnFlows(std::span<const float> scales, std::span<const float> nextScales, std::span<float> flows)
{
    for (std::size_t i = 0; i < flows.size(); ++i)
    {
        flows[i] = LimitFlow(flows[i], scales[i], nextScales[i]);
    }
}

/**
 * @struct ChunkFlows
 * @brief The flows on the four sides of the columns of a chunk, as in ColumnFlows.
 */
struct ChunkFlows
{
    std::span<const float> FromBeforeX;
    std::span<const float> FromBeforeY;
    std::span<const float> ToNextX;
    std::span<const float> ToNextY;

    [[nodiscard]] ColumnFlows Get(std::size_t column) const
    {
        return ColumnFlows{ FromBeforeX[column], FromBeforeY[column], ToNextX[column], ToNextY[column] };
    }
};

void UpdateColumnOutflowScales(const ChunkFlows& flows, std::span<const float> depths, const FlowSettings& settings, std::span<float> scales)
{
    for (std::size_t i = 0; i < scales.size(); ++i)
    {
        scales[i] = GetOutflowScale(depths[i], GetOutflow(flows.Get(i)), settings);
    }
}

void MoveColumnWater(const ChunkFlows& flows, const FlowSettings& settings, std::span<float> depths)
{
    for (std::size_t i = 0; i < depths.size(); ++i)
    {
        depths[i] = MoveDepth(depths[i], flows.Get(i), settings);
    }
}

// --- The neighbors of the columns ---

/** One value for each column of a chunk, to be filled again for each chunk. */
std::vector<float> MakeColumnValues(const FloatGrid& grid)
{
    return std::vector<float>(static_cast<std::size_t>(core::GetCellsPerChunk(grid.GetSpace())));
}

/**
 * Writes the value of the next column along an axis for each column of a chunk.
 * At the edge of the water there is none, and the column gets its own value. So nothing makes it flow there, and the flow stays 0.
 */
void CopyNextsOrOwn(const FloatGrid& grid, int32_t chunk, int32_t axis, std::span<float> nexts)
{
    std::ranges::copy(grid.GetChunkData(chunk), nexts.begin());
    ChunkReader(grid, grid.GetChunkCoord(chunk)).CopyNexts(axis, nexts);
}

/** Writes the flow from the column before along the axis into each column of a chunk. 0 at the edge of the water, where there is none. */
void CopyFlowsFromBefore(const FloatGrid& flows, int32_t chunk, int32_t axis, std::span<float> flowsFromBefore)
{
    std::ranges::fill(flowsFromBefore, 0.0f);
    ChunkReader(flows, flows.GetChunkCoord(chunk)).CopyBefores(axis, flowsFromBefore);
}
} // namespace

void TopWater::CreateChunk(const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights)
{
    // In every grid, so that the i-th chunk stays the same one in all of them
    std::copy(groundHeights.begin(), groundHeights.end(), Grids.GroundHeights.CreateChunk(chunk, 0.0f).begin());
    Grids.Depths.CreateChunk(chunk, 0.0f);
    Grids.FlowsX.CreateChunk(chunk, 0.0f);
    Grids.FlowsY.CreateChunk(chunk, 0.0f);
    Grids.OutflowScales.CreateChunk(chunk, 0.0f);
    Grids.Activities.push_back(WaterChunkActivity{});
}

void TopWater::SetGroundHeights(int32_t index, std::span<const float> groundHeights)
{
    std::copy(groundHeights.begin(), groundHeights.end(), Grids.GroundHeights.GetChunkData(index).begin());
}

void TopWater::UpdateFlows(const WaterRest& rest, const FlowSettings& settings)
{
    UpdateActiveChunks(rest);
    std::vector<float> nextGroundHeights = MakeColumnValues(Grids.GroundHeights);
    std::vector<float> nextDepths = MakeColumnValues(Grids.Depths);
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (!Grids.GetActivity(i).HasFlows)
        {
            continue;
        }
        for (int32_t axis = 0; axis < core::ColumnCoord::AxisCount; ++axis)
        {
            CopyNextsOrOwn(Grids.GroundHeights, i, axis, nextGroundHeights);
            CopyNextsOrOwn(Grids.Depths, i, axis, nextDepths);
            const ColumnPairs columns{ Grids.GroundHeights.GetChunkData(i), Grids.Depths.GetChunkData(i), nextGroundHeights, nextDepths };
            const std::span<float> flows = Grids.GetFlows(axis).GetChunkData(i);
            UpdateColumnFlows(columns, settings, flows);
            if (settings.Friction > 0.0f)
            {
                ApplyColumnFriction(columns, settings.Friction, flows);
            }
        }
    }
}

void TopWater::UpdateOutflowScales(const FlowSettings& settings)
{
    std::vector<float> flowsFromBeforeX = MakeColumnValues(Grids.FlowsX);
    std::vector<float> flowsFromBeforeY = MakeColumnValues(Grids.FlowsY);
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (!Grids.GetActivity(i).HasFlowsAround)
        {
            continue;
        }
        CopyFlowsFromBefore(Grids.FlowsX, i, core::AxisX, flowsFromBeforeX);
        CopyFlowsFromBefore(Grids.FlowsY, i, core::AxisY, flowsFromBeforeY);
        const ChunkFlows flows{ flowsFromBeforeX, flowsFromBeforeY, Grids.FlowsX.GetChunkData(i), Grids.FlowsY.GetChunkData(i) };
        UpdateColumnOutflowScales(flows, Grids.Depths.GetChunkData(i), settings, Grids.OutflowScales.GetChunkData(i));
    }
}

void TopWater::LimitFlows()
{
    std::vector<float> nextScales = MakeColumnValues(Grids.OutflowScales);
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (!Grids.GetActivity(i).HasFlows)
        {
            continue;
        }
        for (int32_t axis = 0; axis < core::ColumnCoord::AxisCount; ++axis)
        {
            CopyNextsOrOwn(Grids.OutflowScales, i, axis, nextScales);
            LimitColumnFlows(Grids.OutflowScales.GetChunkData(i), nextScales, Grids.GetFlows(axis).GetChunkData(i));
        }
    }
}

void TopWater::MoveWater(const FlowSettings& settings)
{
    std::vector<float> flowsFromBeforeX = MakeColumnValues(Grids.FlowsX);
    std::vector<float> flowsFromBeforeY = MakeColumnValues(Grids.FlowsY);
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (!Grids.GetActivity(i).HasFlowsAround)
        {
            continue;
        }
        CopyFlowsFromBefore(Grids.FlowsX, i, core::AxisX, flowsFromBeforeX);
        CopyFlowsFromBefore(Grids.FlowsY, i, core::AxisY, flowsFromBeforeY);
        const ChunkFlows flows{ flowsFromBeforeX, flowsFromBeforeY, Grids.FlowsX.GetChunkData(i), Grids.FlowsY.GetChunkData(i) };
        MoveColumnWater(flows, settings, Grids.Depths.GetChunkData(i));
    }
}

bool TopWater::HasFlowFrom(int32_t index, float minFlow) const
{
    // Without flows, all are 0
    if (!Grids.GetActivity(index).HasFlows)
    {
        return false;
    }
    const auto isFast = [minFlow](float flow) { return std::abs(flow) >= minFlow; };
    return std::ranges::any_of(Grids.FlowsX.GetChunkData(index), isFast) || std::ranges::any_of(Grids.FlowsY.GetChunkData(index), isFast);
}

void TopWater::UpdateActiveChunks(const WaterRest& rest)
{
    const auto hasActiveWater = [&](int32_t chunk) {
        return !rest.IsResting(chunk) && std::ranges::any_of(std::as_const(Grids.Depths).GetChunkData(chunk), IsWet);
    };
    const auto getNeighbors = [this](int32_t chunk) { return Grids.Depths.FindNeighbors(Grids.Depths.GetChunkCoord(chunk)); };
    UpdateActivities(Grids.Activities, hasActiveWater, getNeighbors);
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (const WaterChunkActivity& activity = Grids.GetActivity(i); activity.HadFlows && !activity.HasFlows)
        {
            std::ranges::fill(Grids.FlowsX.GetChunkData(i), 0.0f);
            std::ranges::fill(Grids.FlowsY.GetChunkData(i), 0.0f);
        }
    }
}
} // namespace fudo::water
