// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "LowerWater.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/sim/water/Water.h"

namespace fudo::sim::water
{
core::ValidationResult LowerWater::Validate(std::span<const float> groundHeights, std::span<const LowerWaterLayer> layers)
{
    for (std::size_t i = 0; i < layers.size(); ++i)
    {
        const LowerWaterLayer& layer = layers[i];
        if (layer.ColumnIndex < 0 || static_cast<std::size_t>(layer.ColumnIndex) >= groundHeights.size())
        {
            return core::MakeError(core::ErrorCode::InvalidArgument, "a lower water layer is in a column outside the chunk");
        }
        if (i > 0 && layers[i - 1].ColumnIndex > layer.ColumnIndex)
        {
            return core::MakeError(core::ErrorCode::InvalidArgument, "the lower water layers must be in the order of their columns");
        }
        // Written so that NaN fails too
        if (!(layer.Floor >= -MaxGroundHeight && layer.Ceiling <= MaxGroundHeight && layer.Floor < layer.Ceiling))
        {
            return core::MakeError(
                core::ErrorCode::InvalidArgument, "the floor of a lower water layer must be under its ceiling, and both within MaxGroundHeight");
        }
        const bool isHighest = i == 0 || layers[i - 1].ColumnIndex != layer.ColumnIndex;
        const float floorAbove = isHighest ? groundHeights[static_cast<std::size_t>(layer.ColumnIndex)] : layers[i - 1].Floor;
        if (layer.Ceiling > floorAbove)
        {
            return core::MakeError(core::ErrorCode::InvalidArgument,
                "the water layers of a column must not overlap, and the lower ones must be under the ground height, from the highest to the lowest");
        }
    }
    return core::MakeSuccess();
}

void LowerWater::CreateChunk(const WaterGrids& grids, std::span<const LowerWaterLayer> layers)
{
    ChunkLayers& chunk = Chunks.emplace_back();
    FUDO_ASSERT_MSG(static_cast<int32_t>(Chunks.size()) == grids.Depths.GetChunkCount(), "the chunks must be the same ones as in the grids");
    if (!layers.empty())
    {
        chunk.Layers.assign(layers.begin(), layers.end());
        chunk.Depths.assign(layers.size(), 0.0f);
        chunk.OutflowScales.assign(layers.size(), 0.0f);
        chunk.Flows.assign(layers.size(), ColumnFlows{});

        // Counts the layers of each column, then adds up the counts of the columns before it
        chunk.FirstLayers.assign(static_cast<std::size_t>(core::GetCellsPerChunk(grids.Depths.GetSpace())) + 1, 0);
        for (const LowerWaterLayer& layer : layers)
        {
            ++chunk.FirstLayers[static_cast<std::size_t>(layer.ColumnIndex) + 1];
        }
        for (std::size_t i = 1; i < chunk.FirstLayers.size(); ++i)
        {
            chunk.FirstLayers[i] += chunk.FirstLayers[i - 1];
        }
    }
    UpdatePipes(grids, static_cast<int32_t>(Chunks.size()) - 1);
}

void LowerWater::UpdatePipes(const WaterGrids& grids, int32_t chunk)
{
    const auto [befores, nexts] = grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk));
    const auto hasLayers = [this](const std::optional<int32_t>& index) { return index.has_value() && !GetChunk(*index).Layers.empty(); };
    if (!hasLayers(chunk) && std::ranges::none_of(befores, hasLayers) && std::ranges::none_of(nexts, hasLayers))
    {
        return;
    }

    // The pipes on the sides of this chunk belong to it or to the chunks before it
    MakePipes(grids, chunk);
    for (const std::optional<int32_t>& before : befores)
    {
        if (before.has_value())
        {
            MakePipes(grids, *before);
        }
    }

    // They end in this chunk or one of those around it
    const auto updateEnds = [&](const std::optional<int32_t>& index) {
        if (index.has_value())
        {
            FindJoinedColumns(grids, *index);
            SumFlows(*index, false);
        }
    };
    updateEnds(chunk);
    std::ranges::for_each(befores, updateEnds);
    std::ranges::for_each(nexts, updateEnds);
}

bool LowerWater::IsBefore(const Pipe& a, const Pipe& b)
{
    // Tuples are compared by their first element, and by the next one only where those before it are equal
    const auto getKey = [](const Pipe& pipe) { return std::tuple{ pipe.Axis, pipe.From.Column, pipe.From.Layer, pipe.To.Layer }; };
    return getKey(a) < getKey(b);
}

LowerWater::LayerRange LowerWater::GetLayerRange(const ChunkLayers& chunk, int32_t column)
{
    if (chunk.Layers.empty())
    {
        return LayerRange{};
    }
    return LayerRange{ chunk.FirstLayers[static_cast<std::size_t>(column)], chunk.FirstLayers[static_cast<std::size_t>(column) + 1] };
}

LowerWaterLayer LowerWater::GetSpace(const WaterGrids& grids, const LayerId& id) const
{
    if (id.Layer != TopLayer)
    {
        return GetChunk(id.Chunk).Layers[static_cast<std::size_t>(id.Layer)];
    }
    const float groundHeight = grids.GroundHeights.GetChunkData(id.Chunk)[static_cast<std::size_t>(id.Column)];
    return LowerWaterLayer{ id.Column, groundHeight, std::numeric_limits<float>::infinity() };
}

float LowerWater::GetDepth(const WaterGrids& grids, const LayerId& id) const
{
    return id.Layer != TopLayer ? GetChunk(id.Chunk).Depths[static_cast<std::size_t>(id.Layer)]
                                : grids.Depths.GetChunkData(id.Chunk)[static_cast<std::size_t>(id.Column)];
}

float LowerWater::GetOutflowScale(const WaterGrids& grids, const LayerId& id) const
{
    return id.Layer != TopLayer ? GetChunk(id.Chunk).OutflowScales[static_cast<std::size_t>(id.Layer)]
                                : grids.OutflowScales.GetChunkData(id.Chunk)[static_cast<std::size_t>(id.Column)];
}

float LowerWater::GetPipeLevelDifference(const WaterGrids& grids, const Pipe& pipe) const
{
    return GetLevelDifference(GetSpace(grids, pipe.From).Floor, GetDepth(grids, pipe.From), GetSpace(grids, pipe.To).Floor, GetDepth(grids, pipe.To));
}

void LowerWater::MakePipes(const WaterGrids& grids, int32_t chunk)
{
    ChunkLayers& layers = GetChunk(chunk);
    const std::vector<Pipe> oldPipes = std::move(layers.Pipes);
    layers.Pipes.clear();
    layers.SharedTopPipes.clear();

    const core::ColumnSpace& space = grids.Depths.GetSpace();
    const int32_t lastLocal = core::GetChunkSizeInCells(space) - 1;
    const core::ChunkNeighbors neighbors = grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk));
    for (int32_t axis = 0; axis < core::ColumnCoord::AxisCount; ++axis)
    {
        const std::optional<int32_t> nextChunk = neighbors.Nexts[static_cast<std::size_t>(axis)];
        const int32_t stride = core::GetIndexStride(space, axis);
        core::ForEachColumnInChunk(space, [&](std::size_t index, const core::ColumnCoord& local) {
            const int32_t column = static_cast<int32_t>(index);
            const LayerId from{ chunk, column, TopLayer };
            if (local[axis] < lastLocal)
            {
                MakePipesBetween(grids, from, LayerId{ chunk, column + stride, TopLayer }, axis);
            }
            else if (nextChunk.has_value())
            {
                // The first column along the axis in the next chunk
                MakePipesBetween(grids, from, LayerId{ *nextChunk, column - lastLocal * stride, TopLayer }, axis);
            }
        });
    }

    for (Pipe& pipe : layers.Pipes)
    {
        const auto old = std::lower_bound(oldPipes.begin(), oldPipes.end(), pipe, IsBefore);
        if (old != oldPipes.end() && !IsBefore(pipe, *old))
        {
            pipe.Flow = old->Flow;
        }
    }
}

void LowerWater::MakePipesBetween(const WaterGrids& grids, const LayerId& from, const LayerId& to, int32_t axis)
{
    const LayerRange fromRange = GetLayerRange(GetChunk(from.Chunk), from.Column);
    const LayerRange toRange = GetLayerRange(GetChunk(to.Chunk), to.Column);
    if (fromRange.First == fromRange.End && toRange.First == toRange.End)
    {
        return;
    }

    // The top layer, then the lower ones
    const auto forEachId = [](const LayerId& top, const LayerRange& range, const auto& fn) {
        fn(top);
        for (int32_t layer = range.First; layer < range.End; ++layer)
        {
            fn(LayerId{ top.Chunk, top.Column, layer });
        }
    };
    const auto areJoined = [&](const LayerId& a, const LayerId& b) {
        const LowerWaterLayer spaceA = GetSpace(grids, a);
        const LowerWaterLayer spaceB = GetSpace(grids, b);
        return std::max(spaceA.Floor, spaceB.Floor) < std::min(spaceA.Ceiling, spaceB.Ceiling);
    };
    const auto countJoined = [&](const LayerId& id, const LayerId& otherTop, const LayerRange& otherRange) {
        int32_t count = 0;
        forEachId(otherTop, otherRange, [&](const LayerId& other) { count += areJoined(id, other) ? 1 : 0; });
        return count;
    };

    std::vector<Pipe>& pipes = GetChunk(from.Chunk).Pipes;
    std::vector<Pipe>& sharedTopPipes = GetChunk(from.Chunk).SharedTopPipes;
    forEachId(from, fromRange, [&](const LayerId& fromId) {
        const int32_t fromCount = countJoined(fromId, to, toRange);
        forEachId(to, toRange, [&](const LayerId& toId) {
            if (!areJoined(fromId, toId))
            {
                return;
            }
            const int32_t sharedBy = std::max(fromCount, countJoined(toId, from, fromRange));
            const Pipe pipe{ fromId, toId, axis, 1.0f / static_cast<float>(sharedBy), 0.0f };
            if (fromId.Layer != TopLayer || toId.Layer != TopLayer)
            {
                pipes.push_back(pipe);
            }
            else if (sharedBy > 1)
            {
                sharedTopPipes.push_back(pipe);
            }
        });
    });
}

template <class Fn>
void LowerWater::ForEachPipeEnd(int32_t chunk, Fn&& fn) const
{
    const ChunkLayers& layers = GetChunk(chunk);
    for (const Pipe& pipe : layers.Pipes)
    {
        fn(pipe, pipe.From, true);
        if (pipe.To.Chunk == chunk)
        {
            fn(pipe, pipe.To, false);
        }
    }
    for (const std::optional<int32_t>& before : layers.Befores)
    {
        if (!before.has_value())
        {
            continue;
        }
        for (const Pipe& pipe : GetChunk(*before).Pipes)
        {
            if (pipe.To.Chunk == chunk)
            {
                fn(pipe, pipe.To, false);
            }
        }
    }
}

void LowerWater::FindJoinedColumns(const WaterGrids& grids, int32_t chunk)
{
    ChunkLayers& layers = GetChunk(chunk);
    layers.Befores = grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk)).Befores;

    std::vector<int32_t>& columns = layers.JoinedColumns;
    columns.clear();
    ForEachPipeEnd(chunk, [&columns](const Pipe&, const LayerId& id, bool) {
        if (id.Layer == TopLayer)
        {
            columns.push_back(id.Column);
        }
    });
    std::ranges::sort(columns);
    const auto repeated = std::ranges::unique(columns);
    columns.erase(repeated.begin(), repeated.end());
    layers.TopFlows.assign(columns.empty() ? 0 : static_cast<std::size_t>(core::GetCellsPerChunk(grids.Depths.GetSpace())), ColumnFlows{});
}

void LowerWater::SumFlows(int32_t chunk, bool onlyOutflows)
{
    ChunkLayers& layers = GetChunk(chunk);
    std::ranges::fill(layers.Flows, ColumnFlows{});
    for (const int32_t column : layers.JoinedColumns)
    {
        layers.TopFlows[static_cast<std::size_t>(column)] = ColumnFlows{};
    }
    ForEachPipeEnd(chunk, [&layers, onlyOutflows](const Pipe& pipe, const LayerId& id, bool isStart) {
        const bool isOutflow = isStart ? pipe.Flow > 0.0f : pipe.Flow < 0.0f;
        if (onlyOutflows && !isOutflow)
        {
            return;
        }
        ColumnFlows& flows =
            id.Layer != TopLayer ? layers.Flows[static_cast<std::size_t>(id.Layer)] : layers.TopFlows[static_cast<std::size_t>(id.Column)];
        (isStart ? GetSideNext(flows, pipe.Axis) : GetSideBefore(flows, pipe.Axis)) += pipe.Flow;
    });
}

void LowerWater::UpdateFlows(WaterGrids& grids, const FlowSettings& settings)
{
    for (std::size_t i = 0; i < Chunks.size(); ++i)
    {
        for (const Pipe& pipe : Chunks[i].SharedTopPipes)
        {
            // The grids were updated as if it were a whole pipe
            const float excess = GetPipeLevelDifference(grids, pipe) * (1.0f - pipe.Weight) * settings.FlowPerLevel;
            FloatGrid& flows = pipe.Axis == core::AxisX ? grids.FlowsX : grids.FlowsY;
            flows.GetChunkData(static_cast<int32_t>(i))[static_cast<std::size_t>(pipe.From.Column)] -= excess;
        }
        for (Pipe& pipe : Chunks[i].Pipes)
        {
            pipe.Flow = UpdateFlow(pipe.Flow, GetPipeLevelDifference(grids, pipe) * pipe.Weight, settings);
        }
    }
}

void LowerWater::UpdateOutflowScales(WaterGrids& grids, const FlowSettings& settings)
{
    for (int32_t i = 0; i < static_cast<int32_t>(Chunks.size()); ++i)
    {
        ChunkLayers& layers = GetChunk(i);
        if (layers.Layers.empty() && layers.JoinedColumns.empty())
        {
            continue;
        }
        SumFlows(i, true);
        for (std::size_t layer = 0; layer < layers.Layers.size(); ++layer)
        {
            layers.OutflowScales[layer] = water::GetOutflowScale(layers.Depths[layer], GetOutflow(layers.Flows[layer]), settings);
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
            scales[index] = water::GetOutflowScale(depths[index], GetOutflow(gridFlows) + GetOutflow(layers.TopFlows[index]), settings);
        }
    }
}

void LowerWater::LimitFlows(const WaterGrids& grids)
{
    for (ChunkLayers& layers : Chunks)
    {
        for (Pipe& pipe : layers.Pipes)
        {
            pipe.Flow = LimitFlow(pipe.Flow, GetOutflowScale(grids, pipe.From), GetOutflowScale(grids, pipe.To));
        }
    }
}

void LowerWater::MoveWater(WaterGrids& grids, const FlowSettings& settings)
{
    for (int32_t i = 0; i < static_cast<int32_t>(Chunks.size()); ++i)
    {
        ChunkLayers& layers = GetChunk(i);
        if (layers.Layers.empty() && layers.JoinedColumns.empty())
        {
            continue;
        }
        SumFlows(i, false);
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
    ChunkLayers& layers = GetChunk(chunk);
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
    const ChunkLayers& layers = GetChunk(chunk);
    const LayerRange range = GetLayerRange(layers, column);
    for (int32_t i = range.First; i < range.End; ++i)
    {
        const std::size_t index = static_cast<std::size_t>(i);
        const LowerWaterLayer& space = layers.Layers[index];
        // The water passes only through the part under the ceiling
        const float passedDepth = std::min(layers.Depths[index], space.Ceiling - space.Floor);
        fn(WaterLayer{ space.Floor, space.Ceiling, layers.Depths[index], GetVelocity(layers.Flows[index], passedDepth, cellSize) });
    }
}
} // namespace fudo::sim::water
