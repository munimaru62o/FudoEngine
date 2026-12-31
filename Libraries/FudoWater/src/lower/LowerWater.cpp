// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "lower/LowerWater.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#include "TopWater.h"
#include "WaterChunkActivity.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/WaterLayer.h"
#include "lower/LowerWaterHandover.h"
#include "lower/LowerWaterLayers.h"

namespace fudo::water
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

/**
 * @struct SidePipe
 * @brief A pipe on the side between two columns, and how deep the water is where it passes through it (m).
 */
struct SidePipe
{
    Pipe& Target;
    float PassedDepth;
};

/**
 * The depths of the water in all pipes that share the width with a pipe, and in the pipe itself, added up (m).
 * On the layer at its start or at its end, whichever has more.
 *
 * @param pipes All pipes on the side that the pipe is on.
 */
float GetSharedDepth(std::span<const SidePipe> pipes, const Pipe& pipe)
{
    float fromDepth = 0.0f;
    float toDepth = 0.0f;
    for (const SidePipe& other : pipes)
    {
        if (other.Target.From == pipe.From)
        {
            fromDepth += other.PassedDepth;
        }
        if (other.Target.To == pipe.To)
        {
            toDepth += other.PassedDepth;
        }
    }
    return std::max(fromDepth, toDepth);
}

/** A pipe that gets narrower loses the flow through the width it had, so the water in it does not get faster. */
void SetWeight(Pipe& pipe, float weight)
{
    if (weight < pipe.Weight)
    {
        pipe.Flow *= weight / pipe.Weight;
    }
    pipe.Weight = weight;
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

void LowerWater::KeepTopFlows(const WaterGrids& grids)
{
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        // The activity is still the one of the step before. The flows were already 0 then, here and in the grids
        if (const WaterChunkActivity& activity = grids.GetActivity(i); !activity.HadFlows && !activity.HasFlows)
        {
            continue;
        }
        for (Pipe& pipe : Layers.GetChunk(i).SharedTopPipes)
        {
            pipe.Flow = GetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column);
        }
    }
}

void LowerWater::UpdateFlows(WaterGrids& grids, const FlowSettings& settings)
{
    UpdateActiveChunks(grids);
    UpdateWeights(grids);
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        ChunkLayers& layers = Layers.GetChunk(i);
        // Without flows, those in the grids and in the pipes are 0, and stay so
        if (grids.GetActivity(i).HasFlows)
        {
            for (Pipe& pipe : layers.SharedTopPipes)
            {
                UpdatePipeFlow(grids, pipe, settings);
                SetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column, pipe.Flow);
            }
        }
        if (Layers.GetActivity(i).HasFlows)
        {
            for (Pipe& pipe : layers.Pipes)
            {
                UpdatePipeFlow(grids, pipe, settings);
            }
        }
    }
}

void LowerWater::ApplyFriction(WaterGrids& grids, const FlowSettings& settings)
{
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        ChunkLayers& layers = Layers.GetChunk(i);
        // Without flows, those in the grids and in the pipes are 0, and stay so
        if (grids.GetActivity(i).HasFlows)
        {
            for (Pipe& pipe : layers.SharedTopPipes)
            {
                ApplyPipeFriction(grids, pipe, settings);
                SetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column, pipe.Flow);
            }
        }
        if (Layers.GetActivity(i).HasFlows)
        {
            for (Pipe& pipe : layers.Pipes)
            {
                ApplyPipeFriction(grids, pipe, settings);
            }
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
        const WaterChunkActivity& activity = Layers.GetActivity(i);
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

void LowerWater::UpdateWeights(const WaterGrids& grids)
{
    std::vector<SidePipe> pipes;
    for (int32_t i = 0; i < Layers.GetChunkCount(); ++i)
    {
        // Without flow, the weights change nothing
        if (!Layers.GetActivity(i).HasFlows && !grids.GetActivity(i).HasFlows)
        {
            continue;
        }
        ChunkLayers& layers = Layers.GetChunk(i);
        for (const SharedSide& side : layers.SharedSides)
        {
            pipes.clear();
            if (side.TopPipe.has_value())
            {
                Pipe& pipe = layers.SharedTopPipes[static_cast<std::size_t>(*side.TopPipe)];
                pipes.push_back(SidePipe{ pipe, GetPipePassedDepth(grids, pipe) });
            }
            for (int32_t index = side.FirstPipe; index < side.EndPipe; ++index)
            {
                Pipe& pipe = layers.Pipes[static_cast<std::size_t>(index)];
                pipes.push_back(SidePipe{ pipe, GetPipePassedDepth(grids, pipe) });
            }
            for (const SidePipe& pipe : pipes)
            {
                const float sharedDepth = GetSharedDepth(pipes, pipe.Target);
                const float weight = sharedDepth > 0.0f ? pipe.PassedDepth / sharedDepth : 0.0f;
                SetWeight(pipe.Target, weight);
            }
        }
    }
}

// These two are called for each pipe. Without inline, MSVC does not expand them into the loops,
// and a step with water in all lower layers takes about 10% longer

inline void LowerWater::UpdatePipeFlow(const WaterGrids& grids, Pipe& pipe, const FlowSettings& settings) const
{
    const float levelDifference = GetPipeLevelDifference(grids, pipe);
    pipe.Flow = UpdateFlow(pipe.Flow, levelDifference * pipe.Weight, settings);
}

inline void LowerWater::ApplyPipeFriction(const WaterGrids& grids, Pipe& pipe, const FlowSettings& settings) const
{
    // No water passes through it
    if (pipe.Weight <= 0.0f)
    {
        pipe.Flow = 0.0f;
        return;
    }
    // A pipe with a part of the width has the same flow for each meter of its width as a whole pipe with more flow
    const float friction = settings.Friction / pipe.Weight;
    pipe.Flow = GetFlowAfterFriction(pipe.Flow, GetPipePassedDepth(grids, pipe), friction);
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
    return std::clamp(passedDepth, 0.0f, opening.Ceiling - opening.Floor);
}
} // namespace fudo::water
