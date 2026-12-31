// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <span>

#include "WaterGrids.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/water/LowerWaterSurfaceColumn.h"
#include "fudo/water/WaterLayer.h"
#include "lower/LowerWaterLayers.h"

namespace fudo::water
{
/**
 * Calls fn for each surface of the water in the lower layers of a chunk, as Water::ForEachLowerSurface describes.
 *
 * The layers of a surface are found by going from a lower layer to the lowest one that is open to it in each column next to it.
 * This does not depend on the water, so a surface keeps its layers until the ground changes.
 *
 * @param getLayer Gives the water in a layer.
 */
void ForEachLowerSurface(const WaterGrids& grids, const LowerWaterLayers& layers, int32_t chunk,
    core::FunctionRef<WaterLayer(const LayerId&)> getLayer, core::FunctionRef<void(std::span<const LowerWaterSurfaceColumn>)> fn);

/** Writes where the surfaces of the lower layers are drawn in a chunk, as Water::GetLowerSurfaceHeights describes. */
bool GetLowerSurfaceHeights(const WaterGrids& grids, const LowerWaterLayers& layers, int32_t chunk, std::span<WaterSurfaceHeights> heights);
} // namespace fudo::water
