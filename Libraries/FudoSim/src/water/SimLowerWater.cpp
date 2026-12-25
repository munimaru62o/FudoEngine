// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "LowerWater.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <span>
#include <utility>

#include "ChunkActivity.h"
#include "LowerLayers.h"
#include "LowerWaterHandover.h"
#include "TopWater.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"

namespace fudo::sim::water
{
namespace
{
/** The water in the layer with this index in chunk.Layers. */
WaterLayer MakeWaterLayer(const ChunkLayers& chunk, std::size_t index, float cellSize)
{
    const LowerWaterLayer& space = chunk.Layers[index];
    WaterLayer layer{ space.Floor, space.Ceiling, chunk.Depths[index], WaterVelocity{} };
    // The water passes only through the part under the ceiling
    layer.Velocity = GetVelocity(chunk.Flows[index], GetFilledHeight(layer), cellSize);
    return layer;
}
} // namespace

void LowerWater::CreateChunk(WaterGrids& grids, std::span<const LowerWaterLayer> layers)
{
    AddChunkLayers(grids, Layers, layers);
}

void LowerWater::SetGround(TopWater& topWater, int32_t chunk, std::span<const float> groundHeights, std::span<const LowerWaterLayer> layers)
{
    ChangeGround(topWater, Layers, chunk, groundHeights, layers);
}

void LowerWater::UpdateFlows(WaterGrids& grids, const FlowSettings& settings)
{
    UpdateActiveChunks(grids);
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        // Otherwise their flows in the grids are 0, and stay so
        if (grids.GetActivity(i).HasFlows)
        {
            for (Pipe& pipe : Layers.GetChunk(i).SharedTopPipes)
            {
                // The grids were updated as if it were a whole pipe
                const float excess = GetPipeLevelDifference(grids, pipe) * (1.0f - pipe.Weight) * settings.FlowPerLevel;
                pipe.Flow = GetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column) - excess;
                SetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column, pipe.Flow);
            }
        }
        if (!Layers.GetActivity(i).HasFlows)
        {
            continue;
        }
        for (Pipe& pipe : Layers.GetChunk(i).Pipes)
        {
            pipe.Flow = UpdateFlow(pipe.Flow, GetPipeLevelDifference(grids, pipe) * pipe.Weight, settings);
        }
    }
}

void LowerWater::ApplyFriction(WaterGrids& grids, const FlowSettings& settings)
{
    // A pipe with a part of the width has the same flow for each meter of its width as a whole pipe with more flow
    const auto applyTo = [&](const Pipe& pipe) {
        return GetFlowAfterFriction(pipe.Flow, GetPipePassedDepth(grids, pipe), settings.Friction / pipe.Weight);
    };
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        if (grids.GetActivity(i).HasFlows)
        {
            for (const Pipe& pipe : Layers.GetChunk(i).SharedTopPipes)
            {
                // The friction in the grids was for a whole pipe, so it is calculated again from the flow before it
                SetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column, applyTo(pipe));
            }
        }
        if (!Layers.GetActivity(i).HasFlows)
        {
            continue;
        }
        for (Pipe& pipe : Layers.GetChunk(i).Pipes)
        {
            pipe.Flow = applyTo(pipe);
        }
    }
}

void LowerWater::UpdateOutflowScales(WaterGrids& grids, const FlowSettings& settings)
{
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        ChunkLayers& layers = Layers.GetChunk(i);
        if (!Layers.GetActivity(i).HasFlowsAround)
        {
            continue;
        }
        Layers.SumFlows(i, true);
        for (std::size_t layer = 0; layer < layers.Layers.size(); ++layer)
        {
            layers.OutflowScales[layer] = GetOutflowScale(layers.Depths[layer], GetOutflow(layers.Flows[layer]), settings);
        }

        // The water of a top layer has to be enough for its pipes in the grids and here together
        const core::ColumnChunkCoord coord = grids.Depths.GetChunkCoord(i);
        const ChunkReader flowsX(grids.FlowsX, coord);
        const ChunkReader flowsY(grids.FlowsY, coord);
        const std::span<const float> depths = std::as_const(grids.Depths).GetChunkData(i);
        const std::span<float> scales = grids.OutflowScales.GetChunkData(i);
        for (const int32_t column : layers.JoinedColumns)
        {
            const std::size_t index = static_cast<std::size_t>(column);
            const ColumnFlows gridFlows = GetColumnFlows(flowsX, flowsY, core::IndexToLocal(grids.Depths.GetSpace(), column));
            scales[index] = GetOutflowScale(depths[index], GetOutflow(gridFlows) + GetOutflow(layers.TopToLowerFlows[index]), settings);
        }
    }
}

void LowerWater::LimitFlows(const WaterGrids& grids)
{
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        if (!Layers.GetActivity(i).HasFlows)
        {
            continue;
        }
        for (Pipe& pipe : Layers.GetChunk(i).Pipes)
        {
            pipe.Flow = LimitFlow(pipe.Flow, Layers.GetOutflowScale(grids, pipe.From), Layers.GetOutflowScale(grids, pipe.To));
        }
    }
}

void LowerWater::MoveWater(WaterGrids& grids, const FlowSettings& settings)
{
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        ChunkLayers& layers = Layers.GetChunk(i);
        if (!Layers.GetActivity(i).HasFlowsAround)
        {
            continue;
        }
        Layers.SumFlows(i, false);
        for (std::size_t layer = 0; layer < layers.Layers.size(); ++layer)
        {
            layers.Depths[layer] = MoveDepth(layers.Depths[layer], layers.Flows[layer], settings);
        }
        // The flows in the grids already moved their part
        const std::span<float> depths = grids.Depths.GetChunkData(i);
        for (const int32_t column : layers.JoinedColumns)
        {
            const std::size_t index = static_cast<std::size_t>(column);
            depths[index] = MoveDepth(depths[index], layers.TopToLowerFlows[index], settings);
        }
    }
}

WaterLayer LowerWater::GetLayer(const LayerId& id, float cellSize) const
{
    return MakeWaterLayer(Layers.GetChunk(id.Chunk), static_cast<std::size_t>(id.Layer), cellSize);
}

void LowerWater::ForEachLayer(int32_t chunk, int32_t column, float cellSize, core::FunctionRef<void(const WaterLayer&)> fn) const
{
    const ChunkLayers& layers = Layers.GetChunk(chunk);
    const LayerRange range = GetLayerRange(layers, column);
    for (int32_t i = range.First; i < range.End; ++i)
    {
        fn(MakeWaterLayer(layers, static_cast<std::size_t>(i), cellSize));
    }
}

void LowerWater::ForEachLayerInChunk(int32_t chunk, float cellSize, core::FunctionRef<void(int32_t, const WaterLayer&)> fn) const
{
    const ChunkLayers& layers = Layers.GetChunk(chunk);
    for (std::size_t i = 0; i < layers.Layers.size(); ++i)
    {
        fn(layers.Layers[i].ColumnIndex, MakeWaterLayer(layers, i, cellSize));
    }
}

void LowerWater::UpdateActiveChunks(const WaterGrids& grids)
{
    const auto isWet = [&](int32_t chunk) {
        const ChunkLayers& layers = Layers.GetChunk(chunk);
        const std::span<const float> topDepths = grids.Depths.GetChunkData(chunk);
        const auto isTopWet = [&](int32_t column) { return IsWet(topDepths[static_cast<std::size_t>(column)]); };
        return std::ranges::any_of(layers.Depths, IsWet) || std::ranges::any_of(layers.JoinedColumns, isTopWet);
    };

    UpdateActivities(Layers.GetActivities(), isWet, [this](int32_t chunk) { return Layers.GetChunk(chunk).Neighbors; });
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        ChunkLayers& layers = Layers.GetChunk(i);
        const ChunkActivity& activity = Layers.GetActivity(i);
        if (activity.HadFlows && !activity.HasFlows)
        {
            std::ranges::fill(layers.Pipes | std::views::transform(&Pipe::Flow), 0.0f);
        }
        // They are read even then: water can come over the ground into a joined top layer during the step
        if (activity.HadFlowsAround && !activity.HasFlowsAround)
        {
            std::ranges::fill(layers.Flows, ColumnFlows{});
            std::ranges::fill(layers.TopToLowerFlows, ColumnFlows{});
        }
    }
}

float LowerWater::GetPipeLevelDifference(const WaterGrids& grids, const Pipe& pipe) const
{
    return GetLevelDifference(Layers.GetSpace(grids, pipe.From).Floor,
        Layers.GetDepth(grids, pipe.From),
        Layers.GetSpace(grids, pipe.To).Floor,
        Layers.GetDepth(grids, pipe.To));
}

float LowerWater::GetPipePassedDepth(const WaterGrids& grids, const Pipe& pipe) const
{
    const float passedDepth = GetPassedDepth(Layers.GetSpace(grids, pipe.From).Floor,
        Layers.GetDepth(grids, pipe.From),
        Layers.GetSpace(grids, pipe.To).Floor,
        Layers.GetDepth(grids, pipe.To));
    const HeightRange opening = Layers.GetOpening(grids, pipe.From, pipe.To);
    return std::min(passedDepth, opening.Ceiling - opening.Floor);
}
} // namespace fudo::sim::water
