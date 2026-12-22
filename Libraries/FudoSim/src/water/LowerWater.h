// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/water/WaterLayer.h"

namespace fudo::sim::water
{
/**
 * @class LowerWater
 * @brief The layers of water under the top one (e.g. under bridges and in tunnels), and the pipes that join them to the layers next to them.
 *
 * TopWater calculates the top layer in its grids as if there were no other.
 * After each part of a step there, the function of the same name here does that part for the lower layers,
 * and corrects the top layer where it is joined to them.
 * So where there are no lower layers, nothing is added to the calculation of the top one.
 *
 * Two layers in neighboring columns are joined by a pipe if they are open to each other at some height.
 * Where a layer is joined to several on one side, the pipes there share the width of one:
 * each has the weight 1 / (the number of pipes on that side of the layer), or of the other layer if that has more.
 * So the weights on a side never add up to more than 1, and the limit of the step in IsFlowStable holds for any layers.
 *
 * The i-th chunk is the same one as in the grids. The grids given to each function must be the same ones every time.
 */
class LowerWater
{
  private:
    /** The LayerId::Layer of the top layer, which is in the grids. */
    static constexpr int32_t TopLayer = -1;

    /**
     * @struct LayerId
     * @brief One layer of one column.
     */
    struct LayerId
    {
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
     * @struct Pipe
     * @brief The pipe between a layer (From) and one in the next column along an axis (To).
     */
    struct Pipe
    {
        LayerId From;
        LayerId To;
        int32_t Axis;
        /** The part of a whole pipe that it has (more than 0, up to 1). */
        float Weight;
        /** The flow from From to To (m^3/s). Not used for a pipe between two top layers, whose flow is in the grids. */
        float Flow;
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

        /** The pipes with a lower layer at one end or both, from the columns of this chunk. In the order of IsBefore. */
        std::vector<Pipe> Pipes;

        /** The pipes between two top layers with a weight below 1, since another pipe is on the same side. */
        std::vector<Pipe> SharedTopPipes;

        /** The columns of this chunk whose top layer is joined to a lower one, in increasing order. */
        std::vector<int32_t> JoinedColumns;

        /** Like Flows for the top layer of each column, 0 where it is not joined. Without the flows in the grids. Empty if none is joined. */
        std::vector<ColumnFlows> TopFlows;

        /** The chunks before this one along each axis, as in ChunkNeighbors. Their pipes can end here. */
        std::array<std::optional<int32_t>, core::ColumnCoord::AxisCount> Befores;
    };

  public:
    /**
     * Fails with ErrorCode::InvalidArgument if the layers are not as Water::CreateChunk needs them.
     *
     * @param groundHeights Checked already.
     */
    [[nodiscard]] static core::ValidationResult Validate(std::span<const float> groundHeights, std::span<const LowerWaterLayer> layers);

  public:
    /** Adds the lower layers of the chunk that was created last in the grids, without water. They must have passed Validate. */
    void CreateChunk(const WaterGrids& grids, std::span<const LowerWaterLayer> layers);

    /** Joins the layers in and around a chunk again after its ground heights changed. Pipes that stay keep their flow. */
    void UpdatePipes(const WaterGrids& grids, int32_t chunk);

    // The parts of a step, each after the one of the top layer

    void UpdateFlows(WaterGrids& grids, const FlowSettings& settings);
    void UpdateOutflowScales(WaterGrids& grids, const FlowSettings& settings);
    void LimitFlows(const WaterGrids& grids);
    void MoveWater(WaterGrids& grids, const FlowSettings& settings);

    /** The lower layers of a chunk, in the order of ChunkLayers::Layers. */
    [[nodiscard]] std::span<const LowerWaterLayer> GetLayers(int32_t chunk) const { return GetChunk(chunk).Layers; }

    /** The depth of the lower layer that a height belongs to, or nullptr if it belongs to the top layer (see AddWaterCommand). */
    [[nodiscard]] float* FindDepth(int32_t chunk, int32_t column, double height);

    /** The flows between the top layer of each column of a chunk and lower layers. Empty if there are none in the chunk. */
    [[nodiscard]] std::span<const ColumnFlows> GetTopFlows(int32_t chunk) const { return GetChunk(chunk).TopFlows; }

    /** Calls fn for the lower layers of a column, from the highest to the lowest. */
    void ForEachLayer(int32_t chunk, int32_t column, float cellSize, core::FunctionRef<void(const WaterLayer&)> fn) const;

  private:
    /** Whether a comes before b in ChunkLayers::Pipes: by the axis, the column, and the layers from the highest to the lowest. */
    [[nodiscard]] static bool IsBefore(const Pipe& a, const Pipe& b);

    /** The sides of a layer that a pipe along an axis is on, at its end and at its start. */
    [[nodiscard]] static float& GetSideBefore(ColumnFlows& flows, int32_t axis)
    {
        return axis == core::AxisX ? flows.FromBeforeX : flows.FromBeforeY;
    }
    [[nodiscard]] static float& GetSideNext(ColumnFlows& flows, int32_t axis) { return axis == core::AxisX ? flows.ToNextX : flows.ToNextY; }

    [[nodiscard]] ChunkLayers& GetChunk(int32_t chunk) { return Chunks[static_cast<std::size_t>(chunk)]; }
    [[nodiscard]] const ChunkLayers& GetChunk(int32_t chunk) const { return Chunks[static_cast<std::size_t>(chunk)]; }

    /** Empty (First is End) if the column has no lower layers. */
    [[nodiscard]] static LayerRange GetLayerRange(const ChunkLayers& chunk, int32_t column);

    /** The floor and the ceiling of a layer. */
    [[nodiscard]] LowerWaterLayer GetSpace(const WaterGrids& grids, const LayerId& id) const;

    [[nodiscard]] float GetDepth(const WaterGrids& grids, const LayerId& id) const;
    [[nodiscard]] float GetOutflowScale(const WaterGrids& grids, const LayerId& id) const;

    /** How much higher the level of the water at the start of a pipe is than at its end (m). */
    [[nodiscard]] float GetPipeLevelDifference(const WaterGrids& grids, const Pipe& pipe) const;

    /** Makes the pipes from the columns of a chunk. */
    void MakePipes(const WaterGrids& grids, int32_t chunk);

    /** Makes the pipes on the side between two columns. The ids are of their top layers. */
    void MakePipesBetween(const WaterGrids& grids, const LayerId& from, const LayerId& to, int32_t axis);

    /** Finds the columns of a chunk whose top layer is joined to a lower one, from the pipes. */
    void FindJoinedColumns(const WaterGrids& grids, int32_t chunk);

    /** Calls fn(pipe, id, isStart) for each end of a pipe that is on a layer of a chunk, with the layer and whether it is From. */
    template <class Fn>
    void ForEachPipeEnd(int32_t chunk, Fn&& fn) const;

    /**
     * Sums the flows of the pipes on each side of the layers of a chunk, into Flows and TopFlows.
     * Each side is summed on its own, so the rounding does not depend on how the area is divided into chunks.
     *
     * @param onlyOutflows Leaves out the flows that enter the layer.
     */
    void SumFlows(int32_t chunk, bool onlyOutflows);

  private:
    std::vector<ChunkLayers> Chunks;
};
} // namespace fudo::sim::water
