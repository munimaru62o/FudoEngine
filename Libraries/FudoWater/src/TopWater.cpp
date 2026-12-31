// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "TopWater.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "WaterChunkActivity.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/WaterLayer.h"

namespace fudo::water
{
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

void TopWater::UpdateFlows(const FlowSettings& settings)
{
    UpdateActiveChunks();
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (!Grids.GetActivity(i).HasFlows)
        {
            continue;
        }
        const core::ColumnChunkCoord chunk = Grids.Depths.GetChunkCoord(i);
        const ChunkReader groundHeights(Grids.GroundHeights, chunk);
        const ChunkReader depths(Grids.Depths, chunk);
        const std::span<float> flowsX = Grids.FlowsX.GetChunkData(i);
        const std::span<float> flowsY = Grids.FlowsY.GetChunkData(i);
        // X and Y are written out here and in the functions below, so that the compiler knows the axis:
        // a lambda for both that takes the axis as an argument made a step over 10% slower
        core::ForEachColumnInChunk(Grids.Depths.GetSpace(), [&](std::size_t index, const core::ColumnCoord& local) {
            const float groundHeight = groundHeights.Get(local);
            const float depth = depths.Get(local);
            // At the edge of the water there is no next column, and the flow stays 0
            if (const float* nextGroundHeight = groundHeights.TryGetNext(local, core::AxisX); nextGroundHeight != nullptr)
            {
                const float difference = GetLevelDifference(groundHeight, depth, *nextGroundHeight, *depths.TryGetNext(local, core::AxisX));
                flowsX[index] = UpdateFlow(flowsX[index], difference, settings);
            }
            if (const float* nextGroundHeight = groundHeights.TryGetNext(local, core::AxisY); nextGroundHeight != nullptr)
            {
                const float difference = GetLevelDifference(groundHeight, depth, *nextGroundHeight, *depths.TryGetNext(local, core::AxisY));
                flowsY[index] = UpdateFlow(flowsY[index], difference, settings);
            }
        });
    }
}

void TopWater::ApplyFriction(const FlowSettings& settings)
{
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (!Grids.GetActivity(i).HasFlows)
        {
            continue;
        }
        const core::ColumnChunkCoord chunk = Grids.Depths.GetChunkCoord(i);
        const ChunkReader groundHeights(Grids.GroundHeights, chunk);
        const ChunkReader depths(Grids.Depths, chunk);
        const std::span<float> flowsX = Grids.FlowsX.GetChunkData(i);
        const std::span<float> flowsY = Grids.FlowsY.GetChunkData(i);
        core::ForEachColumnInChunk(Grids.Depths.GetSpace(), [&](std::size_t index, const core::ColumnCoord& local) {
            const float groundHeight = groundHeights.Get(local);
            const float depth = depths.Get(local);
            // At the edge of the water there is no next column, and the flow is 0
            if (const float* nextGroundHeight = groundHeights.TryGetNext(local, core::AxisX); nextGroundHeight != nullptr)
            {
                const float passedDepth = GetPassedDepth(groundHeight, depth, *nextGroundHeight, *depths.TryGetNext(local, core::AxisX));
                flowsX[index] = GetFlowAfterFriction(flowsX[index], passedDepth, settings.Friction);
            }
            if (const float* nextGroundHeight = groundHeights.TryGetNext(local, core::AxisY); nextGroundHeight != nullptr)
            {
                const float passedDepth = GetPassedDepth(groundHeight, depth, *nextGroundHeight, *depths.TryGetNext(local, core::AxisY));
                flowsY[index] = GetFlowAfterFriction(flowsY[index], passedDepth, settings.Friction);
            }
        });
    }
}

void TopWater::UpdateOutflowScales(const FlowSettings& settings)
{
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (!Grids.GetActivity(i).HasFlowsAround)
        {
            continue;
        }
        const core::ColumnChunkCoord chunk = Grids.Depths.GetChunkCoord(i);
        const ChunkReader flowsX(Grids.FlowsX, chunk);
        const ChunkReader flowsY(Grids.FlowsY, chunk);
        const std::span<const float> depths = Grids.Depths.GetChunkData(i);
        const std::span<float> scales = Grids.OutflowScales.GetChunkData(i);
        core::ForEachColumnInChunk(Grids.Depths.GetSpace(), [&](std::size_t index, const core::ColumnCoord& local) {
            const float outflow = GetOutflow(GetColumnFlows(flowsX, flowsY, local));
            scales[index] = GetOutflowScale(depths[index], outflow, settings);
        });
    }
}

void TopWater::LimitFlows()
{
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (!Grids.GetActivity(i).HasFlows)
        {
            continue;
        }
        const ChunkReader scales(Grids.OutflowScales, Grids.Depths.GetChunkCoord(i));
        const std::span<float> flowsX = Grids.FlowsX.GetChunkData(i);
        const std::span<float> flowsY = Grids.FlowsY.GetChunkData(i);
        core::ForEachColumnInChunk(Grids.Depths.GetSpace(), [&](std::size_t index, const core::ColumnCoord& local) {
            const float scale = scales.Get(local);
            if (const float* nextScale = scales.TryGetNext(local, core::AxisX); nextScale != nullptr)
            {
                flowsX[index] = LimitFlow(flowsX[index], scale, *nextScale);
            }
            if (const float* nextScale = scales.TryGetNext(local, core::AxisY); nextScale != nullptr)
            {
                flowsY[index] = LimitFlow(flowsY[index], scale, *nextScale);
            }
        });
    }
}

void TopWater::MoveWater(const FlowSettings& settings)
{
    for (int32_t i = 0; i < Grids.Depths.GetChunkCount(); ++i)
    {
        if (!Grids.GetActivity(i).HasFlowsAround)
        {
            continue;
        }
        const core::ColumnChunkCoord chunk = Grids.Depths.GetChunkCoord(i);
        const ChunkReader flowsX(Grids.FlowsX, chunk);
        const ChunkReader flowsY(Grids.FlowsY, chunk);
        const std::span<float> depths = Grids.Depths.GetChunkData(i);
        core::ForEachColumnInChunk(Grids.Depths.GetSpace(), [&](std::size_t index, const core::ColumnCoord& local) {
            depths[index] = MoveDepth(depths[index], GetColumnFlows(flowsX, flowsY, local), settings);
        });
    }
}

void TopWater::UpdateActiveChunks()
{
    const auto isWet = [this](int32_t chunk) { return std::ranges::any_of(std::as_const(Grids.Depths).GetChunkData(chunk), IsWet); };
    const auto getNeighbors = [this](int32_t chunk) { return Grids.Depths.FindNeighbors(Grids.Depths.GetChunkCoord(chunk)); };
    UpdateActivities(Grids.Activities, isWet, getNeighbors);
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
