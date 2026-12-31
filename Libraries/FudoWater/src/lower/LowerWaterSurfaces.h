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
 * @class LowerWaterSurfaces
 * @brief The surfaces of the water in the lower layers, to draw them. It has the calculations behind the functions of Water for them.
 *
 * It keeps nothing but references to the water, so it is made anew for each use.
 *
 * @warning The grids and the layers must live longer than this.
 */
class LowerWaterSurfaces
{
  public:
    LowerWaterSurfaces(const WaterGrids& grids, const LowerWaterLayers& layers);

  public:
    /**
     * Calls fn for each surface in a chunk, as Water::ForEachLowerSurface describes.
     *
     * The layers of a surface are found by going from a lower layer to the lowest one that is open to it in each column next to it.
     * This does not depend on the water, so a surface keeps its layers until the ground changes.
     *
     * @param getLayer Gives the water in a layer.
     */
    void ForEachSurface(int32_t chunk, core::FunctionRef<WaterLayer(const LayerId&)> getLayer,
        core::FunctionRef<void(std::span<const LowerWaterSurfaceColumn>)> fn) const;

    /** Writes where the surfaces are drawn in a chunk, as Water::GetLowerSurfaceHeights describes. */
    bool GetHeights(int32_t chunk, std::span<WaterSurfaceHeights> heights) const;

    /**
     * The newest revision of the chunks that the surfaces of a chunk are made from, as Water::GetLowerSurfaceRevision describes.
     *
     * @param chunkRevisions One for each chunk.
     */
    [[nodiscard]] uint64_t GetRevision(int32_t chunk, std::span<const uint64_t> chunkRevisions) const;

  private:
    const WaterGrids& Grids;
    const LowerWaterLayers& Layers;
};
} // namespace fudo::water
