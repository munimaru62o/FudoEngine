// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <span>

#include "LowerLayers.h"
#include "TopWater.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/sim/water/WaterLayer.h"

namespace fudo::sim::water
{
/**
 * @class LowerWater
 * @brief The water under the top layer (e.g. under bridges and in tunnels).
 *
 * TopWater calculates the top layer in its grids as if there were no other.
 * After each part of a step there, the function of the same name here does that part for the lower layers,
 * and corrects the top layer where it is joined to them.
 * So where there are no lower layers, nothing is added to the calculation of the top one.
 * Chunks whose lower layers cannot have any flow in a step, since they and all around them are dry, are left out of it.
 * This changes no result, and keeps the many empty spaces of a town with buildings cheap.
 *
 * How the layers are joined is described at LowerLayers.
 * The grids given to each function must be the same ones every time.
 */
class LowerWater
{
  public:
    /** Adds the lower layers of the chunk that was created last in the grids, without water. They must have passed LowerLayers::Validate. */
    void CreateChunk(WaterGrids& grids, std::span<const LowerWaterLayer> layers);

    /** Changes the ground heights and the lower layers of a chunk, as ChangeGround in LowerWaterHandover.h describes. */
    void SetGround(TopWater& topWater, int32_t chunk, std::span<const float> groundHeights, std::span<const LowerWaterLayer> layers);

    // The parts of a step, each after the one of the top layer

    void UpdateFlows(WaterGrids& grids, const FlowSettings& settings);
    void ApplyFriction(WaterGrids& grids, const FlowSettings& settings);
    void UpdateOutflowScales(WaterGrids& grids, const FlowSettings& settings);
    void LimitFlows(const WaterGrids& grids);
    void MoveWater(WaterGrids& grids, const FlowSettings& settings);

    /** To find layers. */
    [[nodiscard]] const LowerLayers& GetLayers() const { return Layers; }

    /** The depth of any layer, from here or from the grids. */
    [[nodiscard]] float& GetDepth(WaterGrids& grids, const LayerId& id) { return Layers.GetDepth(grids, id); }

    /** The water in a lower layer. The id must not be of a top layer. */
    [[nodiscard]] WaterLayer GetLayer(const LayerId& id, float cellSize) const;

    /** The flows between the top layer of each column of a chunk and lower layers. Empty if there are none in the chunk. */
    [[nodiscard]] std::span<const ColumnFlows> GetTopFlows(int32_t chunk) const { return Layers.GetChunk(chunk).TopFlows; }

    /** Calls fn for the lower layers of a column, from the highest to the lowest. */
    void ForEachLayer(int32_t chunk, int32_t column, float cellSize, core::FunctionRef<void(const WaterLayer&)> fn) const;

    /** Calls fn(column index, layer) for the lower layers of a chunk, in the order of the columns, and from the highest to the lowest in a column. */
    void ForEachLayerInChunk(int32_t chunk, float cellSize, core::FunctionRef<void(int32_t, const WaterLayer&)> fn) const;

  private:
    /**
     * Updates which chunks a step has to calculate (HasActivePipes and HasActiveLayers), from the water at its start.
     * No water leaves a dry layer, so the flow of a pipe between two of them is always 0 after LimitFlows.
     * The flows of what is left out are set to 0 here, since the step before can have left some.
     */
    void UpdateActiveChunks(const WaterGrids& grids);

    /** How much higher the level of the water at the start of a pipe is than at its end (m). */
    [[nodiscard]] float GetPipeLevelDifference(const WaterGrids& grids, const Pipe& pipe) const;

    /** How deep the water is where it passes through a pipe (m), at most up to the ceiling. See GetPassedDepth. */
    [[nodiscard]] float GetPipePassedDepth(const WaterGrids& grids, const Pipe& pipe) const;

  private:
    LowerLayers Layers;
};
} // namespace fudo::sim::water
