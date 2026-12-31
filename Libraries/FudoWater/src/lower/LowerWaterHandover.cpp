// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "lower/LowerWaterHandover.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#include "TopWater.h"
#include "WaterGrids.h"
#include "lower/LowerWaterLayers.h"

namespace fudo::water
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
    /** As in Pipe. */
    float Weight;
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

/** Adds the flow of a pipe to flows, if it has one. */
void AddOpenFlow(const WaterGrids& grids, const LowerWaterLayers& lowerLayers, const Pipe& pipe, std::vector<OpenFlow>& flows)
{
    if (pipe.Flow == 0.0f)
    {
        return;
    }
    const LayerId fromTop{ pipe.From.Chunk, pipe.From.Column, TopLayer };
    const LayerId toTop{ pipe.To.Chunk, pipe.To.Column, TopLayer };
    const HeightRange opening = lowerLayers.GetOpening(grids, pipe.From, pipe.To);
    flows.push_back(OpenFlow{ fromTop, toTop, pipe.Axis, opening, pipe.Weight, pipe.Flow });
}

/** Moves the flow of a pipe between two top layers from the grids to flows. The Flow of the pipe is not used. */
void TakeGridFlow(WaterGrids& grids, const LowerWaterLayers& lowerLayers, Pipe pipe, std::vector<OpenFlow>& flows)
{
    pipe.Flow = GetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column);
    SetGridFlow(grids, pipe.Axis, pipe.From.Chunk, pipe.From.Column, 0.0f);
    AddOpenFlow(grids, lowerLayers, pipe, flows);
}

/** Adds the flows of all pipes from the columns of a chunk to flows. Those between two top layers are taken out of the grids. */
void TakeFlowsOfChunk(WaterGrids& grids, const LowerWaterLayers& lowerLayers, int32_t chunk, std::vector<OpenFlow>& flows)
{
    const ChunkLayers& layers = lowerLayers.GetChunk(chunk);
    for (const Pipe& pipe : layers.Pipes)
    {
        AddOpenFlow(grids, lowerLayers, pipe, flows);
    }
    for (const Pipe& pipe : layers.SharedTopPipes)
    {
        TakeGridFlow(grids, lowerLayers, pipe, flows);
    }
    // The flows that are left in the grids are those of whole pipes
    lowerLayers.ForEachSide(grids, chunk, [&](const LayerId& from, const LayerId& to, int32_t axis) {
        TakeGridFlow(grids, lowerLayers, Pipe{ from, to, axis, 1.0f, 0.0f }, flows);
    });
}

/**
 * Takes the flows out of all pipes that LowerWaterLayers::UpdatePipes makes again, including those between two top layers in the grids.
 * Pipes without flow are left out.
 */
[[nodiscard]] std::vector<OpenFlow> TakeFlows(WaterGrids& grids, const LowerWaterLayers& lowerLayers, int32_t chunk)
{
    std::vector<OpenFlow> flows;
    TakeFlowsOfChunk(grids, lowerLayers, chunk, flows);
    const auto neighbors = grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk));
    for (const std::optional<int32_t>& before : neighbors.Befores)
    {
        if (before.has_value())
        {
            TakeFlowsOfChunk(grids, lowerLayers, *before, flows);
        }
    }
    return flows;
}

/** The pipes on the side that a flow is on, from the highest to the lowest. The pipes must be ChunkLayers::Pipes or SharedTopPipes of its chunk. */
[[nodiscard]] std::span<Pipe> FindPipesOnSide(std::vector<Pipe>& pipes, const OpenFlow& flow)
{
    const auto getSide = [](const Pipe& pipe) { return std::pair{ pipe.Axis, pipe.From.Column }; };
    return std::ranges::equal_range(pipes, std::pair{ flow.Axis, flow.FromTop.Column }, {}, getSide);
}

/** Whether two layers are open to each other at some of the heights. */
[[nodiscard]] bool IsOpenAt(
    const WaterGrids& grids, const LowerWaterLayers& lowerLayers, const LayerId& from, const LayerId& to, const HeightRange& heights)
{
    return HasOverlap(heights, lowerLayers.GetOpening(grids, from, to));
}

/** The lowest pipe on the side of a flow that is open where the old one was, or nullptr. Without the pipe between two top layers. */
[[nodiscard]] Pipe* FindLowestOpenPipe(const WaterGrids& grids, LowerWaterLayers& lowerLayers, const OpenFlow& flow)
{
    const std::span<Pipe> pipes = FindPipesOnSide(lowerLayers.GetChunk(flow.FromTop.Chunk).Pipes, flow);
    for (Pipe& pipe : std::views::reverse(pipes))
    {
        if (IsOpenAt(grids, lowerLayers, pipe.From, pipe.To, flow.Opening))
        {
            return &pipe;
        }
    }
    return nullptr;
}

/** Adds the width that a flow had. A whole pipe stays one. */
void AddWeight(Pipe& pipe, float weight)
{
    pipe.Weight = std::min(pipe.Weight + weight, 1.0f);
}

/** Gives a flow to the pipe between the two top layers, which is in the grids. */
void GiveToTopPipe(WaterGrids& grids, LowerWaterLayers& lowerLayers, const OpenFlow& flow)
{
    AddGridFlow(grids, flow.Axis, flow.FromTop.Chunk, flow.FromTop.Column, flow.Flow);
    // One pipe if it shares the width, and none if it is a whole one
    for (Pipe& pipe : FindPipesOnSide(lowerLayers.GetChunk(flow.FromTop.Chunk).SharedTopPipes, flow))
    {
        AddWeight(pipe, flow.Weight);
    }
    // It can be a chunk that had no flows in the grids
    grids.Activities[static_cast<std::size_t>(flow.FromTop.Chunk)] = WaterChunkActivity{};
}

/**
 * Gives each flow to the lowest pipe on the same side that is open at some height where the old one was.
 * Flows that come together are added up, with the widths they had, and a flow whose opening is closed is lost.
 */
void GiveFlows(WaterGrids& grids, LowerWaterLayers& lowerLayers, std::span<const OpenFlow> flows)
{
    for (const OpenFlow& flow : flows)
    {
        if (Pipe* pipe = FindLowestOpenPipe(grids, lowerLayers, flow); pipe != nullptr)
        {
            pipe->Flow += flow.Flow;
            AddWeight(*pipe, flow.Weight);
        }
        // The pipe between the two top layers is above all others
        else if (IsOpenAt(grids, lowerLayers, flow.FromTop, flow.ToTop, flow.Opening))
        {
            GiveToTopPipe(grids, lowerLayers, flow);
        }
    }
}

/** Makes the pipes of a chunk again after its layers changed, with the flows from before. */
void RemakePipes(WaterGrids& grids, LowerWaterLayers& lowerLayers, int32_t chunk, std::span<const OpenFlow> flows)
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
        const HeightRange oldSpace{ old.Floor, old.Ceiling };
        bool stays = false;
        ForEachLayerUpward(GetLayerRange(newLayers, old.ColumnIndex), [&](int32_t layer) {
            const HeightRange newSpace = GetSpace(newLayers, newGroundHeights, old.ColumnIndex, layer);
            stays = stays || HasOverlap(oldSpace, newSpace);
        });
        isRemoved.push_back(!stays);
    }
    return isRemoved;
}

/** For each lower layer of a chunk that is removed, the layers it is joined to. Empty for the others. */
[[nodiscard]] std::vector<std::vector<LayerId>> FindJoinedLayers(
    const LowerWaterLayers& lowerLayers, int32_t chunk, const std::vector<bool>& isRemoved)
{
    std::vector<std::vector<LayerId>> joinedTo(isRemoved.size());
    lowerLayers.ForEachPipeEnd(chunk, [&](const Pipe& pipe, const LayerId& id, bool isStart) {
        const std::size_t index = static_cast<std::size_t>(id.Layer);
        if (id.Layer != TopLayer && isRemoved[index])
        {
            joinedTo[index].push_back(isStart ? pipe.To : pipe.From);
        }
    });
    return joinedTo;
}

/** Sorts the layers, and keeps each only once. */
void RemoveRepeated(std::vector<LayerId>& layers)
{
    std::ranges::sort(layers);
    const auto repeated = std::ranges::unique(layers);
    layers.erase(repeated.begin(), repeated.end());
}

/**
 * The group of removed layers that a removed layer belongs to.
 *
 * @param joinedTo  See FindJoinedLayers.
 * @param isInGroup For each lower layer, whether it is in a group. The members of this group are set to true.
 */
[[nodiscard]] RemovedGroup MakeRemovedGroup(int32_t chunk, int32_t firstMember, std::span<const std::vector<LayerId>> joinedTo,
    const std::vector<bool>& isRemoved, std::vector<bool>& isInGroup)
{
    RemovedGroup group;
    group.Members.push_back(firstMember);
    isInGroup[static_cast<std::size_t>(firstMember)] = true;
    // The group grows while it is visited
    for (std::size_t i = 0; i < group.Members.size(); ++i)
    {
        for (const LayerId& other : joinedTo[static_cast<std::size_t>(group.Members[i])])
        {
            const std::size_t index = static_cast<std::size_t>(other.Layer);
            const bool stays = other.Chunk != chunk || other.Layer == TopLayer || !isRemoved[index];
            if (stays)
            {
                group.Receivers.push_back(other);
            }
            else if (!isInGroup[index])
            {
                group.Members.push_back(other.Layer);
                isInGroup[index] = true;
            }
        }
    }
    RemoveRepeated(group.Receivers);
    return group;
}

/** Divides the lower layers of a chunk that are removed into groups. Each is in exactly one. */
[[nodiscard]] std::vector<RemovedGroup> FindRemovedGroups(const LowerWaterLayers& lowerLayers, int32_t chunk, const std::vector<bool>& isRemoved)
{
    const std::vector<std::vector<LayerId>> joinedTo = FindJoinedLayers(lowerLayers, chunk, isRemoved);
    std::vector<RemovedGroup> groups;
    std::vector<bool> isInGroup(isRemoved.size(), false);
    for (std::size_t layer = 0; layer < isRemoved.size(); ++layer)
    {
        if (isRemoved[layer] && !isInGroup[layer])
        {
            groups.push_back(MakeRemovedGroup(chunk, static_cast<int32_t>(layer), joinedTo, isRemoved, isInGroup));
        }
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
void PushOutWater(WaterGrids& grids, LowerWaterLayers& lowerLayers, int32_t chunk, const std::vector<bool>& isRemoved)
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

/** The depth of a layer of a chunk: from the grids for TopLayer. */
[[nodiscard]] float GetLayerDepth(const ChunkLayers& layers, std::span<const float> topDepths, int32_t column, int32_t layer)
{
    if (layer != TopLayer)
    {
        return layers.Depths[static_cast<std::size_t>(layer)];
    }
    return topDepths[static_cast<std::size_t>(column)];
}

void AddLayerDepth(ChunkLayers& layers, std::span<float> topDepths, int32_t column, int32_t layer, float depth)
{
    if (layer != TopLayer)
    {
        layers.Depths[static_cast<std::size_t>(layer)] += depth;
        return;
    }
    topDepths[static_cast<std::size_t>(column)] += depth;
}

/**
 * Pours the water of an old layer into the new layers of its column that are open at some height where it was.
 * Each is filled up to its ceiling before the water goes to the one above. The highest takes all that is left.
 *
 * @param oldSpace The heights that the old layer was open at.
 */
void PourWater(const HeightRange& oldSpace, float depth, ChunkLayers& newLayers, std::span<const float> newGroundHeights, std::span<float> topDepths,
    int32_t column)
{
    // The highest one found so far. It is filled up only when there is another above it.
    std::optional<int32_t> receiver;
    ForEachLayerUpward(GetLayerRange(newLayers, column), [&](int32_t layer) {
        if (!HasOverlap(oldSpace, GetSpace(newLayers, newGroundHeights, column, layer)))
        {
            return;
        }
        if (receiver.has_value())
        {
            const HeightRange space = GetSpace(newLayers, newGroundHeights, column, *receiver);
            const float room = space.Ceiling - space.Floor - GetLayerDepth(newLayers, topDepths, column, *receiver);
            const float poured = std::clamp(room, 0.0f, depth);
            AddLayerDepth(newLayers, topDepths, column, *receiver, poured);
            depth -= poured;
        }
        receiver = layer;
    });
    if (receiver.has_value())
    {
        AddLayerDepth(newLayers, topDepths, column, *receiver, depth);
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

        // The grids are filled with the new depths, so the old one is taken out first
        const float oldTopDepth = std::exchange(topDepths[static_cast<std::size_t>(column)], 0.0f);
        ForEachLayerUpward(oldRange, [&](int32_t layer) {
            const HeightRange oldSpace = GetSpace(oldLayers, oldGroundHeights, column, layer);
            const float depth = layer != TopLayer ? oldLayers.Depths[static_cast<std::size_t>(layer)] : oldTopDepth;
            PourWater(oldSpace, depth, newLayers, newGroundHeights, topDepths, column);
        });
    }
}
} // namespace

void AddChunkLayers(WaterGrids& grids, LowerWaterLayers& lowerLayers, std::span<const LowerWaterLayer> newLayers)
{
    lowerLayers.AddChunk(grids, MakeChunkLayers(grids.Depths.GetSpace(), newLayers));
    const int32_t chunk = lowerLayers.GetChunkCount() - 1;
    if (lowerLayers.HasLayersAround(grids, chunk))
    {
        RemakePipes(grids, lowerLayers, chunk, TakeFlows(grids, lowerLayers, chunk));
    }
}

void ChangeGround(TopWater& topWater, LowerWaterLayers& lowerLayers, int32_t chunk, std::span<const float> newGroundHeights,
    std::span<const LowerWaterLayer> newLayers)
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
} // namespace fudo::water
