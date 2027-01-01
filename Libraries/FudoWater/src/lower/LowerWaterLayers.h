// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include "WaterChunkActivity.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/WaterLayer.h"

namespace fudo::water
{
/** The LayerId::Layer of the top layer, which is in the grids. */
inline constexpr int32_t TopLayer = -1;

/**
 * @struct LayerId
 * @brief One layer of one column.
 */
struct LayerId
{
    friend auto operator<=>(const LayerId&, const LayerId&) = default;

    /** The index of the chunk. */
    int32_t Chunk;
    /** The index of the column in the chunk. */
    int32_t Column;
    /** The index in ChunkLayers::Layers, or TopLayer. */
    int32_t Layer;
};

/**
 * @struct LayerRange
 * @brief The lower layers of one column: the indices in ChunkLayers::Layers from First to before End.
 */
struct LayerRange
{
    int32_t First = 0;
    int32_t End = 0;
};

/**
 * @struct HeightRange
 * @brief The heights that a layer is open at, or that two layers are open to each other at (m).
 */
struct HeightRange
{
    float Floor;
    /** Infinity if it is open to the sky. */
    float Ceiling;
};

/** The heights that are in both ranges. The ceiling is not above the floor if there are none. */
[[nodiscard]] inline HeightRange GetOverlap(const HeightRange& a, const HeightRange& b)
{
    return HeightRange{ std::max(a.Floor, b.Floor), std::min(a.Ceiling, b.Ceiling) };
}

[[nodiscard]] inline bool HasOverlap(const HeightRange& a, const HeightRange& b)
{
    const HeightRange overlap = GetOverlap(a, b);
    return overlap.Floor < overlap.Ceiling;
}

/**
 * @struct Pipe
 * @brief The pipe between a layer (From) and one in the next column along an axis (To).
 */
struct Pipe
{
    LayerId From;
    LayerId To;
    /** The axis that To is the next column along (AxisX or AxisY). It chooses the side of the columns that the flow is on. */
    int32_t Axis;
    /** The part of the width of a whole pipe that it has (0 to 1), after the last step. See LowerWater::UpdateWeights. */
    float Weight;
    /**
     * The flow from From to To (m^3/s).
     * The flow of a pipe between two top layers is in the grids. Here it is only kept during a step, see LowerWater::KeepTopFlows.
     */
    float Flow;
};

/**
 * @struct SharedSide
 * @brief The pipes on the side between two columns, where some of them share the width.
 */
struct SharedSide
{
    /** The indices in ChunkLayers::Pipes from FirstPipe to before EndPipe. */
    int32_t FirstPipe;
    int32_t EndPipe;
    /** The index in ChunkLayers::SharedTopPipes, or std::nullopt if the top layers are not joined, or share with no other pipe. */
    std::optional<int32_t> TopPipe;
};

/**
 * @struct ChunkLayers
 * @brief The lower layers of a chunk, and what the top layer needs where it is joined to lower ones.
 */
struct ChunkLayers
{
    /** In the order of ColumnIndex, and from the highest to the lowest in a column. */
    std::vector<LowerWaterLayer> Layers;

    /** Where the layers of each column start in Layers, with the end of the last one after them. Empty if there are no layers. */
    std::vector<int32_t> FirstLayers;

    // One value per layer

    std::vector<float> Depths;
    std::vector<float> OutflowScales;
    /** The sums of the flows of the pipes on each side, after the last step. */
    std::vector<ColumnFlows> Flows;

    /**
     * The pipes with a lower layer at one end or both, from the columns of this chunk.
     * By the axis, then the column, then from the highest to the lowest.
     */
    std::vector<Pipe> Pipes;

    /** The pipes between two top layers that share the width with another pipe. In the order of Pipes. */
    std::vector<Pipe> SharedTopPipes;

    /** The sides that pipes of the two lists above share. */
    std::vector<SharedSide> SharedSides;

    /** The columns of this chunk whose top layer is joined to a lower one, in increasing order. */
    std::vector<int32_t> JoinedColumns;

    /**
     * Like Flows, for the top layer of each column: the flows between it and the lower layers of the columns next to it.
     * The flows between two top layers are not in it, but in the grids. 0 where the top layer is not joined, and empty if none is.
     */
    std::vector<ColumnFlows> TopToLowerFlows;

    /** The pipes of the chunks before this one can end here, and those of this chunk can end in the ones after it. */
    core::ChunkNeighbors<core::ColumnCoord::AxisCount> Neighbors;
};

/** The lower layers of a chunk without water, and without pipes yet. The layers must have passed LowerWaterLayers::Validate. */
[[nodiscard]] ChunkLayers MakeChunkLayers(const core::ColumnSpace& space, std::span<const LowerWaterLayer> layers);

/** Empty (First is End) if the column has no lower layers. */
[[nodiscard]] inline LayerRange GetLayerRange(const ChunkLayers& chunk, int32_t column)
{
    if (chunk.Layers.empty())
    {
        return LayerRange{};
    }
    return LayerRange{ chunk.FirstLayers[static_cast<std::size_t>(column)], chunk.FirstLayers[static_cast<std::size_t>(column) + 1] };
}

/** The floor and the ceiling of a layer: the one with this index in chunk.Layers, or TopLayer. */
[[nodiscard]] inline HeightRange GetLayerSpace(const ChunkLayers& chunk, std::span<const float> groundHeights, int32_t column, int32_t layer)
{
    if (layer == TopLayer)
    {
        return HeightRange{ groundHeights[static_cast<std::size_t>(column)], std::numeric_limits<float>::infinity() };
    }
    const LowerWaterLayer& lower = chunk.Layers[static_cast<std::size_t>(layer)];
    return HeightRange{ lower.Floor, lower.Ceiling };
}

/** The depth of a layer: the one with this index in chunk.Layers, or TopLayer. */
[[nodiscard]] inline float GetLayerDepth(const ChunkLayers& chunk, std::span<const float> topDepths, int32_t column, int32_t layer)
{
    if (layer == TopLayer)
    {
        return topDepths[static_cast<std::size_t>(column)];
    }
    return chunk.Depths[static_cast<std::size_t>(layer)];
}

inline void SetLayerDepth(ChunkLayers& chunk, std::span<float> topDepths, int32_t column, int32_t layer, float depth)
{
    if (layer == TopLayer)
    {
        topDepths[static_cast<std::size_t>(column)] = depth;
        return;
    }
    chunk.Depths[static_cast<std::size_t>(layer)] = depth;
}

inline void AddLayerDepth(ChunkLayers& chunk, std::span<float> topDepths, int32_t column, int32_t layer, float depth)
{
    SetLayerDepth(chunk, topDepths, column, layer, GetLayerDepth(chunk, topDepths, column, layer) + depth);
}

/** Calls fn(layer) for the layers of a column from the lowest to the highest, with TopLayer as the last one. */
template <class Fn>
void ForEachLayerUpward(const LayerRange& range, Fn&& fn)
{
    for (int32_t layer = range.End - 1; layer >= range.First; --layer)
    {
        fn(layer);
    }
    fn(TopLayer);
}

/**
 * @class LowerWaterLayers
 * @brief The layers of water under the top one, and the pipes that join them to the layers next to them.
 *
 * It keeps them and answers questions about them. LowerWater moves the water in them,
 * and ChangeGround (LowerWaterHandover.h) replaces them when the ground changes.
 *
 * Two layers in neighboring columns are joined by a pipe if they are open to each other at some height.
 * Where a layer is joined to several on one side, the pipes there share the width of one (see LowerWater::UpdateWeights).
 *
 * The i-th chunk is the same one as in the grids. The grids given to each function must be the same ones every time.
 */
class LowerWaterLayers
{
  public:
    /**
     * Fails with ErrorCode::InvalidArgument if the layers are not as Water::CreateChunk needs them.
     *
     * @param groundHeights Checked already.
     */
    [[nodiscard]] static core::ValidationResult Validate(std::span<const float> groundHeights, std::span<const LowerWaterLayer> layers);

  public:
    [[nodiscard]] int32_t GetChunkCount() const { return static_cast<int32_t>(Chunks.size()); }
    [[nodiscard]] ChunkLayers& GetChunk(int32_t chunk) { return Chunks[static_cast<std::size_t>(chunk)]; }
    [[nodiscard]] const ChunkLayers& GetChunk(int32_t chunk) const { return Chunks[static_cast<std::size_t>(chunk)]; }

    /**
     * What a step has to calculate in each chunk, for Pipes and the layers they join.
     * IsWet means water in a lower layer, or in a top layer that is joined to one. Without flows around, Flows and TopToLowerFlows are all 0.
     */
    [[nodiscard]] std::span<WaterChunkActivity> GetActivities() { return Activities; }
    [[nodiscard]] const WaterChunkActivity& GetActivity(int32_t chunk) const { return Activities[static_cast<std::size_t>(chunk)]; }

    /** Adds the layers of the chunk that was created last in the grids. UpdatePipes and UpdatePipeEnds have to be called after it. */
    void AddChunk(const WaterGrids& grids, ChunkLayers layers);

    // The values of any layer, from here or from the grids

    [[nodiscard]] HeightRange GetSpace(const WaterGrids& grids, const LayerId& id) const
    {
        return GetLayerSpace(GetChunk(id.Chunk), grids.GroundHeights.GetChunkData(id.Chunk), id.Column, id.Layer);
    }
    [[nodiscard]] float GetDepth(const WaterGrids& grids, const LayerId& id) const
    {
        return GetLayerDepth(GetChunk(id.Chunk), grids.Depths.GetChunkData(id.Chunk), id.Column, id.Layer);
    }
    void SetDepth(WaterGrids& grids, const LayerId& id, float depth)
    {
        SetLayerDepth(GetChunk(id.Chunk), grids.Depths.GetChunkData(id.Chunk), id.Column, id.Layer, depth);
    }
    void AddDepth(WaterGrids& grids, const LayerId& id, float depth)
    {
        AddLayerDepth(GetChunk(id.Chunk), grids.Depths.GetChunkData(id.Chunk), id.Column, id.Layer, depth);
    }
    [[nodiscard]] float GetOutflowScale(const WaterGrids& grids, const LayerId& id) const
    {
        if (id.Layer != TopLayer)
        {
            return GetChunk(id.Chunk).OutflowScales[static_cast<std::size_t>(id.Layer)];
        }
        return grids.OutflowScales.GetChunkData(id.Chunk)[static_cast<std::size_t>(id.Column)];
    }

    /** The heights that the layers at the ends of a pipe are open to each other at. */
    [[nodiscard]] HeightRange GetOpening(const WaterGrids& grids, const LayerId& from, const LayerId& to) const
    {
        return GetOverlap(GetSpace(grids, from), GetSpace(grids, to));
    }

    /**
     * The layer that a height in a column belongs to (m): the lowest one whose ceiling is above it.
     * So a height in the ground under a layer belongs to that layer, and any height to the top layer where there are no lower ones.
     * Everything that finds water by a position uses this.
     */
    [[nodiscard]] LayerId FindLayer(int32_t chunk, int32_t column, double height) const;

    /** Calls fn(id) for the layers of a column from the one that bottom belongs to up to the one that top belongs to (see FindLayer). */
    template <class Fn>
    void ForEachLayerBetween(int32_t chunk, int32_t column, double bottom, double top, Fn&& fn) const;

    /**
     * The layer of a column next to a layer that its water goes on in, to read the water across columns.
     * Like FindLayer, but only among the layers that are open to from at some height.
     * If all of their ceilings are at the height or below it, the highest of them.
     *
     * @return std::nullopt if none is open to from, e.g. in the wall of a tunnel.
     */
    [[nodiscard]] std::optional<LayerId> FindLayerOpenTo(
        const WaterGrids& grids, const LayerId& from, int32_t chunk, int32_t column, double height) const;

    /** Whether a chunk or one next to it has lower layers. If not, all its water is in the grids. */
    [[nodiscard]] bool HasLayersAround(const WaterGrids& grids, int32_t chunk) const;

    /** Calls fn(from, to, axis) for each side between a column of a chunk and the next one along an axis, with the ids of their top layers. */
    template <class Fn>
    void ForEachSide(const WaterGrids& grids, int32_t chunk, Fn&& fn) const;

    /** Calls fn(pipe, id, isStart) for each end of a pipe that is on a layer of a chunk, with the layer and whether it is From. */
    template <class Fn>
    void ForEachPipeEnd(int32_t chunk, Fn&& fn) const;

    /** Makes the pipes on all sides of the columns of a chunk again, without flow. */
    void UpdatePipes(const WaterGrids& grids, int32_t chunk);

    /**
     * Updates what the layers in and around a chunk keep about their pipes, after the pipes or their flows changed.
     * Their WaterChunkActivity starts again.
     */
    void UpdatePipeEnds(const WaterGrids& grids, int32_t chunk);

    /**
     * Sums the flows of the pipes on each side of the layers of a chunk, into Flows and TopToLowerFlows.
     * Each side is summed on its own, so the rounding does not depend on how the area is divided into chunks.
     *
     * @param onlyOutflows Leaves out the flows that enter the layer.
     */
    void SumFlows(int32_t chunk, bool onlyOutflows);

  private:
    /** Makes the pipes from the columns of a chunk, without flow. */
    void MakePipes(const WaterGrids& grids, int32_t chunk);

    /** Makes the pipes on the side between two columns. The ids are of their top layers. */
    void MakePipesBetween(const WaterGrids& grids, const LayerId& from, const LayerId& to, int32_t axis);

    /** Finds the columns of a chunk whose top layer is joined to a lower one, from the pipes. */
    void FindJoinedColumns(const WaterGrids& grids, int32_t chunk);

  private:
    std::vector<ChunkLayers> Chunks;

    /** One for each chunk. */
    std::vector<WaterChunkActivity> Activities;
};

template <class Fn>
void LowerWaterLayers::ForEachLayerBetween(int32_t chunk, int32_t column, double bottom, double top, Fn&& fn) const
{
    const LayerId lowest = FindLayer(chunk, column, bottom);
    const LayerId highest = FindLayer(chunk, column, top);
    bool isBetween = false;
    ForEachLayerUpward(GetLayerRange(GetChunk(chunk), column), [&](int32_t layer) {
        isBetween = isBetween || layer == lowest.Layer;
        if (isBetween)
        {
            fn(LayerId{ chunk, column, layer });
        }
        isBetween = isBetween && layer != highest.Layer;
    });
}

template <class Fn>
void LowerWaterLayers::ForEachSide(const WaterGrids& grids, int32_t chunk, Fn&& fn) const
{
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
                fn(from, LayerId{ chunk, column + stride, TopLayer }, axis);
            }
            else if (nextChunk.has_value())
            {
                // The first column along the axis in the next chunk
                fn(from, LayerId{ *nextChunk, column - lastLocal * stride, TopLayer }, axis);
            }
        });
    }
}

template <class Fn>
void LowerWaterLayers::ForEachPipeEnd(int32_t chunk, Fn&& fn) const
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
    for (const std::optional<int32_t>& before : layers.Neighbors.Befores)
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
} // namespace fudo::water
