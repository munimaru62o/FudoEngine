// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "lower/LowerWaterLayers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/water/WaterLayer.h"

namespace fudo::water
{
namespace
{
/**
 * The lowest layer of a column whose ceiling is above a height, among those that isCandidate(layer) is true for.
 * If there is none, the highest of them, or std::nullopt if it is true for none.
 */
template <class Fn>
std::optional<int32_t> FindLowestLayerAbove(const ChunkLayers& layers, int32_t column, double height, Fn&& isCandidate)
{
    std::optional<int32_t> found;
    bool isCeilingAbove = false;
    ForEachLayerUpward(GetLayerRange(layers, column), [&](int32_t layer) {
        if (isCeilingAbove || !isCandidate(layer))
        {
            return;
        }
        found = layer;
        // The top layer has no ceiling
        if (layer == TopLayer)
        {
            isCeilingAbove = true;
        }
        else
        {
            const double ceiling = static_cast<double>(layers.Layers[static_cast<std::size_t>(layer)].Ceiling);
            isCeilingAbove = height < ceiling;
        }
    });
    return found;
}
} // namespace

ChunkLayers MakeChunkLayers(const core::ColumnSpace& space, std::span<const LowerWaterLayer> layers)
{
    ChunkLayers chunk;
    if (layers.empty())
    {
        return chunk;
    }
    chunk.Layers.assign(layers.begin(), layers.end());
    chunk.Depths.assign(layers.size(), 0.0f);
    chunk.OutflowScales.assign(layers.size(), 0.0f);
    chunk.Flows.assign(layers.size(), ColumnFlows{});

    // Counts the layers of each column, then adds up the counts of the columns before it
    chunk.FirstLayers.assign(static_cast<std::size_t>(core::GetCellsPerChunk(space)) + 1, 0);
    for (const LowerWaterLayer& layer : layers)
    {
        ++chunk.FirstLayers[static_cast<std::size_t>(layer.ColumnIndex) + 1];
    }
    for (std::size_t i = 1; i < chunk.FirstLayers.size(); ++i)
    {
        chunk.FirstLayers[i] += chunk.FirstLayers[i - 1];
    }
    return chunk;
}

LayerId LowerWaterLayers::FindLayer(int32_t chunk, int32_t column, double height) const
{
    const std::optional<int32_t> layer = FindLowestLayerAbove(GetChunk(chunk), column, height, [](int32_t) { return true; });
    return LayerId{ chunk, column, layer.value_or(TopLayer) };
}

std::optional<LayerId> LowerWaterLayers::FindLayerOpenTo(
    const WaterGrids& grids, const LayerId& from, int32_t chunk, int32_t column, double height) const
{
    const HeightRange fromSpace = GetSpace(grids, from);
    const std::optional<int32_t> layer = FindLowestLayerAbove(GetChunk(chunk), column, height, [&](int32_t candidate) {
        return HasOverlap(fromSpace, GetSpace(grids, LayerId{ chunk, column, candidate }));
    });
    return layer.has_value() ? std::optional(LayerId{ chunk, column, *layer }) : std::nullopt;
}

core::ValidationResult LowerWaterLayers::Validate(std::span<const float> groundHeights, std::span<const LowerWaterLayer> layers)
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
        if (!(layer.Floor >= -MaxWaterGroundHeight && layer.Ceiling <= MaxWaterGroundHeight && layer.Floor < layer.Ceiling))
        {
            return core::MakeError(
                core::ErrorCode::InvalidArgument, "the floor of a lower water layer must be under its ceiling, and both within MaxWaterGroundHeight");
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

void LowerWaterLayers::AddChunk(const WaterGrids& grids, ChunkLayers layers)
{
    Chunks.push_back(std::move(layers));
    Activities.push_back(WaterChunkActivity{});
    FUDO_ASSERT_MSG(GetChunkCount() == grids.Depths.GetChunkCount(), "the chunks must be the same ones as in the grids");
}

bool LowerWaterLayers::HasLayersAround(const WaterGrids& grids, int32_t chunk) const
{
    const auto [befores, nexts] = grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk));
    const auto hasLayers = [this](const std::optional<int32_t>& index) { return index.has_value() && !GetChunk(*index).Layers.empty(); };
    return hasLayers(chunk) || std::ranges::any_of(befores, hasLayers) || std::ranges::any_of(nexts, hasLayers);
}

void LowerWaterLayers::UpdatePipes(const WaterGrids& grids, int32_t chunk)
{
    // The pipes on the sides of this chunk belong to it or to the chunks before it
    MakePipes(grids, chunk);
    for (const std::optional<int32_t>& before : grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk)).Befores)
    {
        if (before.has_value())
        {
            MakePipes(grids, *before);
        }
    }
}

void LowerWaterLayers::MakePipes(const WaterGrids& grids, int32_t chunk)
{
    ChunkLayers& layers = GetChunk(chunk);
    layers.Pipes.clear();
    layers.SharedTopPipes.clear();
    layers.SharedSides.clear();
    ForEachSide(grids, chunk, [&](const LayerId& from, const LayerId& to, int32_t axis) { MakePipesBetween(grids, from, to, axis); });
}

void LowerWaterLayers::MakePipesBetween(const WaterGrids& grids, const LayerId& from, const LayerId& to, int32_t axis)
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
    const auto areJoined = [&](const LayerId& a, const LayerId& b) { return HasOverlap(GetSpace(grids, a), GetSpace(grids, b)); };
    const auto countJoined = [&](const LayerId& id, const LayerId& otherTop, const LayerRange& otherRange) {
        int32_t count = 0;
        forEachId(otherTop, otherRange, [&](const LayerId& other) { count += areJoined(id, other) ? 1 : 0; });
        return count;
    };

    std::vector<Pipe>& pipes = GetChunk(from.Chunk).Pipes;
    std::vector<Pipe>& sharedTopPipes = GetChunk(from.Chunk).SharedTopPipes;
    SharedSide side{ static_cast<int32_t>(pipes.size()), 0, std::nullopt };
    bool hasSharedPipes = false;
    forEachId(from, fromRange, [&](const LayerId& fromId) {
        const int32_t fromCount = countJoined(fromId, to, toRange);
        forEachId(to, toRange, [&](const LayerId& toId) {
            if (!areJoined(fromId, toId))
            {
                return;
            }
            const bool isShared = fromCount > 1 || countJoined(toId, from, fromRange) > 1;
            hasSharedPipes = hasSharedPipes || isShared;
            // The part of a shared pipe follows from the water
            const float weight = isShared ? 0.0f : 1.0f;
            const Pipe pipe{ fromId, toId, axis, weight, 0.0f };
            if (fromId.Layer != TopLayer || toId.Layer != TopLayer)
            {
                pipes.push_back(pipe);
            }
            else if (isShared)
            {
                side.TopPipe = static_cast<int32_t>(sharedTopPipes.size());
                sharedTopPipes.push_back(pipe);
            }
        });
    });
    if (hasSharedPipes)
    {
        side.EndPipe = static_cast<int32_t>(pipes.size());
        GetChunk(from.Chunk).SharedSides.push_back(side);
    }
}

void LowerWaterLayers::UpdatePipeEnds(const WaterGrids& grids, int32_t chunk)
{
    const auto [befores, nexts] = grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk));
    // The pipes end in this chunk or one of those around it
    const auto updateEnds = [&](const std::optional<int32_t>& index) {
        if (index.has_value())
        {
            FindJoinedColumns(grids, *index);
            SumFlows(*index, false);
            Activities[static_cast<std::size_t>(*index)] = WaterChunkActivity{};
        }
    };
    updateEnds(chunk);
    std::ranges::for_each(befores, updateEnds);
    std::ranges::for_each(nexts, updateEnds);
}

void LowerWaterLayers::FindJoinedColumns(const WaterGrids& grids, int32_t chunk)
{
    ChunkLayers& layers = GetChunk(chunk);
    layers.Neighbors = grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk));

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
    layers.TopToLowerFlows.assign(columns.empty() ? 0 : static_cast<std::size_t>(core::GetCellsPerChunk(grids.Depths.GetSpace())), ColumnFlows{});
}

void LowerWaterLayers::SumFlows(int32_t chunk, bool onlyOutflows)
{
    ChunkLayers& layers = GetChunk(chunk);
    std::ranges::fill(layers.Flows, ColumnFlows{});
    for (const int32_t column : layers.JoinedColumns)
    {
        layers.TopToLowerFlows[static_cast<std::size_t>(column)] = ColumnFlows{};
    }
    ForEachPipeEnd(chunk, [&layers, onlyOutflows](const Pipe& pipe, const LayerId& id, bool isStart) {
        const bool isOutflow = isStart ? pipe.Flow > 0.0f : pipe.Flow < 0.0f;
        if (onlyOutflows && !isOutflow)
        {
            return;
        }
        ColumnFlows& layerFlows =
            id.Layer != TopLayer ? layers.Flows[static_cast<std::size_t>(id.Layer)] : layers.TopToLowerFlows[static_cast<std::size_t>(id.Column)];
        if (isStart)
        {
            AddFlowToNext(layerFlows, pipe.Axis, pipe.Flow);
        }
        else
        {
            AddFlowFromBefore(layerFlows, pipe.Axis, pipe.Flow);
        }
    });
}
} // namespace fudo::water
