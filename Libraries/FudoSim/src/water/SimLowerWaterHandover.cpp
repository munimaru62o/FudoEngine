// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "LowerWaterHandover.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#include "LowerLayers.h"
#include "TopWater.h"
#include "WaterGrids.h"

namespace fudo::sim::water
{
namespace
{
/**
 * @struct OpenFlow
 * @brief The flow of a pipe and the heights it is open at, to find the pipe that carries it on after the layers changed.
 */
struct OpenFlow
{
    /** The top layers of the columns that the pipe is between, whichever layers it joins. */
    LayerId FromTop;
    LayerId ToTop;
    int32_t Axis;
    HeightRange Opening;
    float Flow;
};

/**
 * @struct RemovedGroup
 * @brief Lower layers of one chunk that are removed together and are joined to each other, e.g. a tunnel that is filled in.
 */
struct RemovedGroup
{
    /** The indices in ChunkLayers::Layers. */
    std::vector<int32_t> Members;
    /** The layers that stay and are joined to a member, each once. They can be in another chunk. */
    std::vector<LayerId> Receivers;
};

/**
 * Takes the flows out of all pipes that LowerLayers::UpdatePipes makes again, including those between two top layers in the grids.
 * Pipes without flow are left out.
 */
[[nodiscard]] std::vector<OpenFlow> TakeFlows(WaterGrids& grids, const LowerLayers& lowerLayers, int32_t chunk)
{
    std::vector<OpenFlow> flows;
    const auto takeFrom = [&](const std::optional<int32_t>& index) {
        if (!index.has_value())
        {
            return;
        }
        for (const Pipe& pipe : lowerLayers.GetChunk(*index).Pipes)
        {
            if (pipe.Flow != 0.0f)
            {
                const HeightRange opening = lowerLayers.GetOpening(grids, pipe.From, pipe.To);
                const LayerId fromTop{ pipe.From.Chunk, pipe.From.Column, TopLayer };
                const LayerId toTop{ pipe.To.Chunk, pipe.To.Column, TopLayer };
                flows.push_back(OpenFlow{ fromTop, toTop, pipe.Axis, opening, pipe.Flow });
            }
        }
        lowerLayers.ForEachSide(grids, *index, [&](const LayerId& from, const LayerId& to, int32_t axis) {
            if (const float flow = GetGridFlow(grids, axis, from.Chunk, from.Column); flow != 0.0f)
            {
                flows.push_back(OpenFlow{ from, to, axis, lowerLayers.GetOpening(grids, from, to), flow });
                SetGridFlow(grids, axis, from.Chunk, from.Column, 0.0f);
            }
        });
    };
    takeFrom(chunk);
    std::ranges::for_each(grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk)).Befores, takeFrom);
    return flows;
}

/**
 * Gives each flow to the lowest pipe on the same side that is open at some height where the old one was.
 * Flows that come together are added up, and a flow whose opening is closed is lost.
 */
void GiveFlows(WaterGrids& grids, LowerLayers& lowerLayers, std::span<const OpenFlow> flows)
{
    const auto getSide = [](const Pipe& pipe) { return std::pair{ pipe.Axis, pipe.From.Column }; };
    const auto isOpenAt = [&](const HeightRange& oldOpening, const LayerId& from, const LayerId& to) {
        return HasOverlap(oldOpening, lowerLayers.GetOpening(grids, from, to));
    };
    for (const OpenFlow& flow : flows)
    {
        // The openings of the pipes on one side never overlap, and are in the order from the highest to the lowest
        const auto pipes =
            std::ranges::equal_range(lowerLayers.GetChunk(flow.FromTop.Chunk).Pipes, std::pair{ flow.Axis, flow.FromTop.Column }, {}, getSide);
        const auto lowestFirst = std::views::reverse(pipes);
        const auto pipe =
            std::ranges::find_if(lowestFirst, [&](const Pipe& candidate) { return isOpenAt(flow.Opening, candidate.From, candidate.To); });
        if (pipe != lowestFirst.end())
        {
            pipe->Flow += flow.Flow;
        }
        // The pipe between the two top layers is in the grids. It is above all others.
        else if (isOpenAt(flow.Opening, flow.FromTop, flow.ToTop))
        {
            AddGridFlow(grids, flow.Axis, flow.FromTop.Chunk, flow.FromTop.Column, flow.Flow);
            // It can be a chunk that had no flows in the grids
            grids.Activities[static_cast<std::size_t>(flow.FromTop.Chunk)] = ChunkActivity{};
        }
    }
}

/** Makes the pipes of a chunk again after its layers changed, with the flows from before. */
void RemakePipes(WaterGrids& grids, LowerLayers& lowerLayers, int32_t chunk, std::span<const OpenFlow> flows)
{
    lowerLayers.UpdatePipes(grids, chunk);
    GiveFlows(grids, lowerLayers, flows);
    lowerLayers.UpdatePipeEnds(grids, chunk);
}

/** For each old lower layer, whether it is open at no height where a new layer of its column is. */
[[nodiscard]] std::vector<bool> FindRemovedLayers(const ChunkLayers& oldLayers, const ChunkLayers& newLayers, std::span<const float> newGroundHeights)
{
    std::vector<bool> isRemoved;
    for (const LowerWaterLayer& old : oldLayers.Layers)
    {
        bool stays = false;
        ForEachLayerUpward(GetLayerRange(newLayers, old.ColumnIndex), [&](int32_t layer) {
            stays = stays || HasOverlap(HeightRange{ old.Floor, old.Ceiling }, GetSpace(newLayers, newGroundHeights, old.ColumnIndex, layer));
        });
        isRemoved.push_back(!stays);
    }
    return isRemoved;
}

[[nodiscard]] std::vector<RemovedGroup> FindRemovedGroups(const LowerLayers& lowerLayers, int32_t chunk, const std::vector<bool>& isRemoved)
{
    // The layers that each removed one is joined to
    std::vector<std::vector<LayerId>> joinedTo(isRemoved.size());
    lowerLayers.ForEachPipeEnd(chunk, [&](const Pipe& pipe, const LayerId& id, bool isStart) {
        if (id.Layer != TopLayer && isRemoved[static_cast<std::size_t>(id.Layer)])
        {
            joinedTo[static_cast<std::size_t>(id.Layer)].push_back(isStart ? pipe.To : pipe.From);
        }
    });

    std::vector<RemovedGroup> groups;
    std::vector<bool> isInGroup(isRemoved.size(), false);
    for (std::size_t first = 0; first < isRemoved.size(); ++first)
    {
        if (!isRemoved[first] || isInGroup[first])
        {
            continue;
        }
        isInGroup[first] = true;
        RemovedGroup& group = groups.emplace_back();
        group.Members.push_back(static_cast<int32_t>(first));
        // The group grows while it is visited
        for (std::size_t i = 0; i < group.Members.size(); ++i)
        {
            for (const LayerId& other : joinedTo[static_cast<std::size_t>(group.Members[i])])
            {
                const std::size_t index = static_cast<std::size_t>(other.Layer);
                if (other.Chunk != chunk || other.Layer == TopLayer || !isRemoved[index])
                {
                    group.Receivers.push_back(other);
                }
                else if (!isInGroup[index])
                {
                    isInGroup[index] = true;
                    group.Members.push_back(other.Layer);
                }
            }
        }
        std::ranges::sort(group.Receivers);
        const auto repeated = std::ranges::unique(group.Receivers);
        group.Receivers.erase(repeated.begin(), repeated.end());
    }
    return groups;
}

/** The lowest layer that stays above a removed one in its column. */
[[nodiscard]] LayerId FindLayerAbove(const ChunkLayers& layers, int32_t chunk, int32_t removedLayer, const std::vector<bool>& isRemoved)
{
    const int32_t column = layers.Layers[static_cast<std::size_t>(removedLayer)].ColumnIndex;
    for (int32_t layer = removedLayer - 1; layer >= GetLayerRange(layers, column).First; --layer)
    {
        if (!isRemoved[static_cast<std::size_t>(layer)])
        {
            return LayerId{ chunk, column, layer };
        }
    }
    return LayerId{ chunk, column, TopLayer };
}

/**
 * Moves the water out of the lower layers of a chunk that are removed.
 * The layers of a group push it out together, so it leaves a long tunnel at its ends even if the whole tunnel is filled in at once.
 */
void PushOutWater(WaterGrids& grids, LowerLayers& lowerLayers, int32_t chunk, const std::vector<bool>& isRemoved)
{
    ChunkLayers& layers = lowerLayers.GetChunk(chunk);
    for (const RemovedGroup& group : FindRemovedGroups(lowerLayers, chunk, isRemoved))
    {
        double groupDepth = 0.0;
        for (const int32_t member : group.Members)
        {
            const float depth = std::exchange(layers.Depths[static_cast<std::size_t>(member)], 0.0f);
            groupDepth += depth;
            if (group.Receivers.empty())
            {
                // Closed in on all sides, so it goes up in its own column
                lowerLayers.AddDepth(grids, FindLayerAbove(layers, chunk, member, isRemoved), depth);
            }
        }
        for (const LayerId& receiver : group.Receivers)
        {
            lowerLayers.AddDepth(grids, receiver, static_cast<float>(groupDepth / static_cast<double>(group.Receivers.size())));
        }
    }
}

/** Moves the water of a chunk into newLayers, and into the grids for the top layer. PushOutWater has to be called before. */
void HandOverWater(WaterGrids& grids, const ChunkLayers& oldLayers, int32_t chunk, ChunkLayers& newLayers, std::span<const float> newGroundHeights)
{
    const std::span<const float> oldGroundHeights = std::as_const(grids.GroundHeights).GetChunkData(chunk);
    const std::span<float> topDepths = grids.Depths.GetChunkData(chunk);
    for (int32_t column = 0; column < static_cast<int32_t>(topDepths.size()); ++column)
    {
        const LayerRange oldRange = GetLayerRange(oldLayers, column);
        const LayerRange newRange = GetLayerRange(newLayers, column);
        if (oldRange.First == oldRange.End && newRange.First == newRange.End)
        {
            continue;
        }

        const float oldTopDepth = std::exchange(topDepths[static_cast<std::size_t>(column)], 0.0f);
        const auto getNewDepth = [&](int32_t layer) -> float& {
            return layer != TopLayer ? newLayers.Depths[static_cast<std::size_t>(layer)] : topDepths[static_cast<std::size_t>(column)];
        };
        ForEachLayerUpward(oldRange, [&](int32_t oldLayer) {
            const HeightRange oldSpace = GetSpace(oldLayers, oldGroundHeights, column, oldLayer);
            float depth = oldLayer != TopLayer ? oldLayers.Depths[static_cast<std::size_t>(oldLayer)] : oldTopDepth;

            // Each new layer is filled up to its ceiling before the water goes to the one above. The highest takes all that is left.
            std::optional<int32_t> receiver;
            ForEachLayerUpward(newRange, [&](int32_t newLayer) {
                if (!HasOverlap(oldSpace, GetSpace(newLayers, newGroundHeights, column, newLayer)))
                {
                    return;
                }
                if (receiver.has_value())
                {
                    const HeightRange space = GetSpace(newLayers, newGroundHeights, column, *receiver);
                    float& newDepth = getNewDepth(*receiver);
                    const float filled = std::clamp(space.Ceiling - space.Floor - newDepth, 0.0f, depth);
                    newDepth += filled;
                    depth -= filled;
                }
                receiver = newLayer;
            });
            if (receiver.has_value())
            {
                getNewDepth(*receiver) += depth;
            }
        });
    }
}
} // namespace

void AddChunkLayers(WaterGrids& grids, LowerLayers& lowerLayers, std::span<const LowerWaterLayer> newLayers)
{
    lowerLayers.AddChunk(grids, MakeChunkLayers(grids.Depths.GetSpace(), newLayers));
    const int32_t chunk = lowerLayers.GetChunkCount() - 1;
    if (lowerLayers.HasLayersAround(grids, chunk))
    {
        RemakePipes(grids, lowerLayers, chunk, TakeFlows(grids, lowerLayers, chunk));
    }
}

void ChangeGround(
    TopWater& topWater, LowerLayers& lowerLayers, int32_t chunk, std::span<const float> newGroundHeights, std::span<const LowerWaterLayer> newLayers)
{
    WaterGrids& grids = topWater.GetGrids();
    if (newLayers.empty() && !lowerLayers.HasLayersAround(grids, chunk))
    {
        topWater.SetGroundHeights(chunk, newGroundHeights);
        return;
    }

    ChunkLayers& layers = lowerLayers.GetChunk(chunk);
    ChunkLayers changedLayers = MakeChunkLayers(grids.Depths.GetSpace(), newLayers);
    const std::vector<OpenFlow> flows = TakeFlows(grids, lowerLayers, chunk);
    PushOutWater(grids, lowerLayers, chunk, FindRemovedLayers(layers, changedLayers, newGroundHeights));
    HandOverWater(grids, layers, chunk, changedLayers, newGroundHeights);

    topWater.SetGroundHeights(chunk, newGroundHeights);
    layers = std::move(changedLayers);
    RemakePipes(grids, lowerLayers, chunk, flows);
}
} // namespace fudo::sim::water
