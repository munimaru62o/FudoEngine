// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "WaterGrids.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/water/LowerWaterSurfaceColumn.h"
#include "fudo/water/WaterLayer.h"
#include "lower/LowerWaterLayers.h"
#include "lower/LowerWaterSurfaceFinder.h"

namespace fudo::water
{
/**
 * @class LowerWaterSurfaces
 * @brief The surfaces of the water in the lower layers, to draw them. It has the calculations behind the functions of Water for them.
 *
 * It keeps the shapes of the surfaces of a chunk from the first time they are read until the ground near the chunk changes.
 * So they take no time and memory while nothing draws the surfaces, and changing the water does not make them anew.
 *
 * @warning The grids and the layers must live longer than this, and stay at the same place.
 * @warning Reading the surfaces of a chunk can write its shapes, in the const functions too.
 *          Several threads can read the surfaces of different chunks at once, but not those of the same chunk.
 */
class LowerWaterSurfaces
{
  public:
    LowerWaterSurfaces(const WaterGrids& grids, const LowerWaterLayers& layers);

  public:
    /**
     * Removes the shapes that depend on the ground of a chunk, those of the chunks around it too.
     * It must be called after each chunk is created, and each time the ground of one is set.
     */
    void RemoveShapesAround(int32_t chunk);

    /**
     * Calls fn for each surface in a chunk, as Water::ForEachLowerSurface describes.
     *
     * The layers of a surface are found by going from a lower layer to the lowest one that is open to it in each column next to it.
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
    /** Finds the shapes of a chunk if they are not kept yet. */
    [[nodiscard]] const LowerWaterSurfaceShapes& GetShapes(int32_t chunk) const;

  private:
    const WaterGrids& Grids;
    const LowerWaterLayers& Layers;

    /** One for each chunk. std::nullopt until they are read. mutable, since reading keeps them. */
    mutable std::vector<std::optional<LowerWaterSurfaceShapes>> ShapesByChunk;
};
} // namespace fudo::water
