// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>

#include "WaterGrids.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/water/Waterfall.h"
#include "lower/LowerWaterLayers.h"

namespace fudo::water
{
/** Calls fn for the waterfalls of a chunk, as Water::ForEachWaterfall describes. */
void ForEachWaterfallInChunk(
    const WaterGrids& grids, const LowerWaterLayers& layers, int32_t chunk, float minDrop, core::FunctionRef<void(const Waterfall&)> fn);
} // namespace fudo::water
