// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <span>

#include "TopWater.h"
#include "WaterGrids.h"
#include "fudo/water/WaterLayer.h"
#include "lower/LowerWaterLayers.h"

namespace fudo::water
{
// Changes of the layers while the water flows. The water and the flows are handed over from the layers before to those after.
// The new layers must have passed LowerWaterLayers::Validate.

/** Adds the lower layers of the chunk that was created last in the grids, without water. The chunks around it keep their flows. */
void AddChunkLayers(WaterGrids& grids, LowerWaterLayers& lowerLayers, std::span<const LowerWaterLayer> newLayers);

/**
 * Changes the ground heights and the lower layers of a chunk, and hands its water and flows over to the new layers.
 * How the water moves is described at Water::SetGroundHeights.
 *
 * Only this chunk is looked at. If a tunnel is filled in over several chunks, each passes its water on to the next one,
 * so none is lost, but the ends of the tunnel do not get the same amounts.
 *
 * @param topWater Its ground heights are changed here, since the layers before and after the change are compared.
 */
void ChangeGround(TopWater& topWater, LowerWaterLayers& lowerLayers, int32_t chunk, std::span<const float> newGroundHeights,
    std::span<const LowerWaterLayer> newLayers);
} // namespace fudo::water
