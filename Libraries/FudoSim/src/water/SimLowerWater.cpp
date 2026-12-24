// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "LowerWater.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <utility>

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
WaterLayer GetWaterLayer(const ChunkLayers& chunk, std::size_t index, float cellSize)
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
        for (Pipe& pipe : Layers.GetChunk(i).SharedTopPipes)
        {
            // The grids were updated as if it were a whole pipe
            const float excess = GetPipeLevelDifference(grids, pipe) * (1.0f - pipe.Weight) * settings.FlowPerLevel;
            float& flow = GetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column);
            flow -= excess;
            pipe.Flow = flow;
        }
        if (!Layers.GetChunk(i).HasActivePipes)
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
        for (const Pipe& pipe : Layers.GetChunk(i).SharedTopPipes)
        {
            // The friction in the grids was for a whole pipe, so it is calculated again from the flow before it
            GetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column) = applyTo(pipe);
        }
        if (!Layers.GetChunk(i).HasActivePipes)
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
        if (!layers.HasActiveLayers)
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
            scales[index] = GetOutflowScale(depths[index], GetOutflow(gridFlows) + GetOutflow(layers.TopFlows[index]), settings);
        }
    }
}

void LowerWater::LimitFlows(const WaterGrids& grids)
{
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        if (!Layers.GetChunk(i).HasActivePipes)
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
        if (!layers.HasActiveLayers)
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
            depths[index] = MoveDepth(depths[index], layers.TopFlows[index], settings);
        }
    }
}

float* LowerWater::FindDepth(int32_t chunk, int32_t column, double height)
{
    ChunkLayers& layers = Layers.GetChunk(chunk);
    const LayerRange range = GetLayerRange(layers, column);
    // The lowest layer whose ceiling is above the height, so a height in the ground under a layer belongs to that layer
    for (int32_t layer = range.End - 1; layer >= range.First; --layer)
    {
        if (height < static_cast<double>(layers.Layers[static_cast<std::size_t>(layer)].Ceiling))
        {
            return &layers.Depths[static_cast<std::size_t>(layer)];
        }
    }
    return nullptr;
}

void LowerWater::ForEachLayer(int32_t chunk, int32_t column, float cellSize, core::FunctionRef<void(const WaterLayer&)> fn) const
{
    const ChunkLayers& layers = Layers.GetChunk(chunk);
    const LayerRange range = GetLayerRange(layers, column);
    for (int32_t i = range.First; i < range.End; ++i)
    {
        fn(GetWaterLayer(layers, static_cast<std::size_t>(i), cellSize));
    }
}

void LowerWater::ForEachLayerInChunk(int32_t chunk, float cellSize, core::FunctionRef<void(int32_t, const WaterLayer&)> fn) const
{
    const ChunkLayers& layers = Layers.GetChunk(chunk);
    for (std::size_t i = 0; i < layers.Layers.size(); ++i)
    {
        fn(layers.Layers[i].ColumnIndex, GetWaterLayer(layers, i, cellSize));
    }
}

void LowerWater::UpdateActiveChunks(const WaterGrids& grids)
{
    const auto isWet = [&](int32_t chunk) {
        const ChunkLayers& layers = Layers.GetChunk(chunk);
        const std::span<const float> topDepths = grids.Depths.GetChunkData(chunk);
        return std::ranges::any_of(layers.Depths, [](float depth) { return depth > 0.0f; })
            || std::ranges::any_of(layers.JoinedColumns, [&](int32_t column) { return topDepths[static_cast<std::size_t>(column)] > 0.0f; });
    };

    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        Layers.GetChunk(i).IsWet = isWet(i);
    }
    const auto isWetAt = [this](const std::optional<int32_t>& chunk) { return chunk.has_value() && Layers.GetChunk(*chunk).IsWet; };
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        ChunkLayers& layers = Layers.GetChunk(i);
        const bool hadActivePipes = std::exchange(layers.HasActivePipes, layers.IsWet || std::ranges::any_of(layers.Nexts, isWetAt));
        if (hadActivePipes && !layers.HasActivePipes)
        {
            std::ranges::fill(layers.Pipes | std::views::transform(&Pipe::Flow), 0.0f);
        }
    }
    const auto hasActivePipesAt = [this](const std::optional<int32_t>& chunk) { return chunk.has_value() && Layers.GetChunk(*chunk).HasActivePipes; };
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        ChunkLayers& layers = Layers.GetChunk(i);
        const bool hadActiveLayers =
            std::exchange(layers.HasActiveLayers, layers.HasActivePipes || std::ranges::any_of(layers.Befores, hasActivePipesAt));
        if (hadActiveLayers && !layers.HasActiveLayers)
        {
            std::ranges::fill(layers.Flows, ColumnFlows{});
            std::ranges::fill(layers.TopFlows, ColumnFlows{});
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
