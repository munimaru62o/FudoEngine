// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <span>

#include "TopWater.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "WaterRest.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/water/WaterLayer.h"
#include "lower/LowerWaterLayers.h"

namespace fudo::water
{
/**
 * @class LowerWater
 * @brief The water under the top layer (e.g. under bridges and in tunnels).
 *
 * After each part of a step in TopWater, the function of the same name here does that part for the lower layers,
 * and corrects the top layer where it is joined to them. So where there are no lower layers, the top one costs no more.
 * Chunks whose lower layers cannot have any flow are left out (see WaterChunkActivity), which keeps the many empty spaces of a town cheap.
 *
 * How the layers are joined is described at LowerWaterLayers.
 * The grids given to each function must be the same ones every time.
 */
class LowerWater
{
  public:
    /** Adds the lower layers of the chunk that was created last in the grids, without water. They must have passed LowerWaterLayers::Validate. */
    void CreateChunk(WaterGrids& grids, std::span<const LowerWaterLayer> layers);

    /** Changes the ground heights and the lower layers of a chunk, as ChangeGround in LowerWaterHandover.h describes. */
    void SetGround(TopWater& topWater, int32_t chunk, std::span<const float> groundHeights, std::span<const LowerWaterLayer> layers);

    /**
     * Keeps the flows of the pipes between two top layers that share the width with others. To be called before TopWater::UpdateFlows,
     * which calculates them as whole pipes. The functions below calculate them again from the flows that were kept.
     */
    void KeepTopFlows(const WaterGrids& grids);

    // The parts of a step, each after the one of the top layer

    void UpdateFlows(WaterGrids& grids, const WaterRest& rest, const FlowSettings& settings);
    void UpdateOutflowScales(WaterGrids& grids, const FlowSettings& settings);
    void LimitFlows(const WaterGrids& grids);
    void MoveWater(WaterGrids& grids, const FlowSettings& settings);

    /** Like TopWater::HasFlowFrom, for the pipes that are not in the grids. */
    [[nodiscard]] bool HasFlowFrom(int32_t chunk, float minFlow) const;

    [[nodiscard]] const LowerWaterLayers& GetLayers() const { return Layers; }

    // The depth of any layer, here or in the grids

    void SetDepth(WaterGrids& grids, const LayerId& id, float depth) { Layers.SetDepth(grids, id, depth); }
    void AddDepth(WaterGrids& grids, const LayerId& id, float depth) { Layers.AddDepth(grids, id, depth); }

    /** The water in a lower layer. The id must not be of a top layer. */
    [[nodiscard]] WaterLayer GetLayer(const LayerId& id, float cellSize) const;

    /** The flows between the top layer of each column of a chunk and lower layers. Empty if there are none in the chunk. */
    [[nodiscard]] std::span<const ColumnFlows> GetTopToLowerFlows(int32_t chunk) const { return Layers.GetChunk(chunk).TopToLowerFlows; }

    /** Calls fn for the lower layers of a column, from the highest to the lowest. */
    void ForEachLayer(int32_t chunk, int32_t column, float cellSize, core::FunctionRef<void(const WaterLayer&)> fn) const;

    /** Calls fn(column index, layer) for the lower layers of a chunk, in the order of the columns, and from the highest to the lowest in a column. */
    void ForEachLayerInChunk(int32_t chunk, float cellSize, core::FunctionRef<void(int32_t, const WaterLayer&)> fn) const;

  private:
    /** Updates LowerWaterLayers::GetActivities, and sets the flows to 0 where they ended. */
    void UpdateActiveChunks(const WaterGrids& grids, const WaterRest& rest);

    /**
     * Divides the width between the pipes that share a side, by how deep the water is where it passes through each of them.
     * So a river goes on under a bridge as if the bridge was not there, if the water does not reach it.
     * The part of a pipe is measured on its layer at the end where the depths add up to more,
     * so the parts on a side of a layer never add up to more than 1, as the limit of the step in IsFlowStable needs it.
     */
    void UpdateWeights(const WaterGrids& grids);

    /**
     * Calls fn(pipe) for each pipe here that can have a flow, to change its Flow.
     * That of a pipe between two top layers is written to the grids after it.
     */
    template <class Fn>
    void ForEachPipeWithFlow(WaterGrids& grids, Fn&& fn);

    // The parts of a step for one pipe, with the part of the width that it has

    void UpdatePipeFlow(const WaterGrids& grids, Pipe& pipe, const FlowSettings& settings) const;
    void ApplyPipeFriction(const WaterGrids& grids, Pipe& pipe, const FlowSettings& settings) const;

    /** How much higher the level of the water at the start of a pipe is than at its end (m). */
    [[nodiscard]] float GetPipeLevelDifference(const WaterGrids& grids, const Pipe& pipe) const;

    /** How deep the water is where it passes through a pipe (m): 0 if none reaches it, and at most up to the ceiling. See GetPassedDepth. */
    [[nodiscard]] float GetPipePassedDepth(const WaterGrids& grids, const Pipe& pipe) const;

  private:
    LowerWaterLayers Layers;
};
} // namespace fudo::water
