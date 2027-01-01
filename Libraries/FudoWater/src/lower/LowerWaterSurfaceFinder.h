// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <vector>

#include "WaterGrids.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/LowerWaterSurfaceColumn.h"
#include "lower/LowerWaterLayers.h"

namespace fudo::water
{
/**
 * How many columns a surface goes on over the open ground, from its lower layers.
 * The last vertex is in the column next to the last drawn one, and reads further from there.
 */
inline constexpr int32_t LowerWaterSurfaceRingCount = LowerWaterSurfaceOpenColumns + 1 + LowerWaterSurfaceReadColumns;

/** How many columns around its chunk LowerWaterSurfaceShapes depends on: also the passages near the columns of the border, for the high ground. */
inline constexpr int32_t LowerWaterHighGroundReach = LowerWaterSurfaceBorder + LowerWaterSurfaceRingCount;

/**
 * @struct LowerWaterSurfaceLayer
 * @brief The layer of a surface in one column of its area.
 */
struct LowerWaterSurfaceLayer
{
    /** The top layer where the water of the surface goes on in the open. std::nullopt if no layer is open to the surface, e.g. in a wall. */
    std::optional<LayerId> Id;

    /** Whether this surface draws the water of the layer. If not, it only needs the values, and another surface draws it. */
    bool IsDrawn = false;
};

/**
 * @class LowerWaterSurfaceArea
 * @brief The columns of a chunk and LowerWaterSurfaceBorder columns around it, along X first, then Y.
 */
class LowerWaterSurfaceArea
{
  public:
    LowerWaterSurfaceArea(const WaterGrids& grids, int32_t chunk);

  public:
    [[nodiscard]] int32_t GetChunk() const { return Chunk; }
    [[nodiscard]] int32_t GetCount() const { return Size * Size; }

    /** The top layer of a column, or std::nullopt if the column is in no chunk. */
    [[nodiscard]] const std::optional<LayerId>& GetTop(int32_t index) const { return Tops[static_cast<std::size_t>(index)]; }

    /** Whether a column is in the chunk itself, and not in the border. */
    [[nodiscard]] bool IsInChunk(int32_t index) const
    {
        const auto isInside = [this](int32_t place) { return place >= LowerWaterSurfaceBorder && place < Size - LowerWaterSurfaceBorder; };
        return isInside(index % Size) && isInside(index / Size);
    }

    /** The square of the distance between the centers of two columns, in columns. */
    [[nodiscard]] int32_t GetSquaredDistance(int32_t first, int32_t second) const
    {
        const int32_t x = first % Size - second % Size;
        const int32_t y = first / Size - second / Size;
        return x * x + y * y;
    }

    /** Calls fn(index) for the columns of the area next to one, on its four sides. */
    template <class Fn>
    void ForEachSide(int32_t index, Fn&& fn) const
    {
        const int32_t x = index % Size;
        const int32_t y = index / Size;
        if (x > 0)
        {
            fn(index - 1);
        }
        if (x + 1 < Size)
        {
            fn(index + 1);
        }
        if (y > 0)
        {
            fn(index - Size);
        }
        if (y + 1 < Size)
        {
            fn(index + Size);
        }
    }

    /** Calls fn(index) for a column and those around it in the area, also the diagonal ones, up to some columns away. */
    template <class Fn>
    void ForEachAround(int32_t index, int32_t distance, Fn&& fn) const
    {
        const int32_t x = index % Size;
        const int32_t y = index / Size;
        for (int32_t aroundY = std::max(y - distance, 0); aroundY <= std::min(y + distance, Size - 1); ++aroundY)
        {
            for (int32_t aroundX = std::max(x - distance, 0); aroundX <= std::min(x + distance, Size - 1); ++aroundX)
            {
                fn(aroundY * Size + aroundX);
            }
        }
    }
    template <class Fn>
    void ForEachAround(int32_t index, Fn&& fn) const
    {
        ForEachAround(index, 1, fn);
    }

    /**
     * Calls fn(index) for the columns of the area that are at most some steps away from a column, each to one of the four sides.
     *
     * @param center A layer of the column. It can be outside of the area.
     */
    template <class Fn>
    void ForEachWithin(const WaterGrids& grids, const LayerId& center, int32_t distance, Fn&& fn) const
    {
        const core::ColumnSpace& space = grids.Depths.GetSpace();
        const core::ColumnCoord first = core::ChunkToCell(space, grids.Depths.GetChunkCoord(Chunk));
        const core::ColumnCoord column =
            core::ChunkToCell(space, grids.Depths.GetChunkCoord(center.Chunk)) + core::IndexToLocal(space, center.Column);
        const int32_t centerX = column.X - first.X + LowerWaterSurfaceBorder;
        const int32_t centerY = column.Y - first.Y + LowerWaterSurfaceBorder;
        for (int32_t y = std::max(centerY - distance, 0); y <= std::min(centerY + distance, Size - 1); ++y)
        {
            const int32_t distanceX = distance - std::abs(y - centerY);
            const int32_t lastX = std::min(centerX + distanceX, Size - 1);
            for (int32_t x = std::max(centerX - distanceX, 0); x <= lastX; ++x)
            {
                fn(y * Size + x);
            }
        }
    }

  private:
    int32_t Chunk;
    int32_t Size;
    std::vector<std::optional<LayerId>> Tops;
};

/**
 * @struct LowerWaterSurfaceShape
 * @brief One surface of a chunk, without its water.
 */
struct LowerWaterSurfaceShape
{
    /** The layer of the surface in each column of the area. */
    std::vector<LowerWaterSurfaceLayer> Layers;

    /** The columns with a lower layer that the surface draws, and those around them that it goes on into (see LowerWaterSurfaceWallColumns). */
    std::vector<bool> ColumnsNearLower;
};

/**
 * @struct LowerWaterSurfaceShapes
 * @brief Everything about the surfaces of a chunk that depends only on the ground, and not on the water.
 */
struct LowerWaterSurfaceShapes
{
    LowerWaterSurfaceArea Area;

    /**
     * The columns of the open water in front of the entrances, that the lower surfaces have to draw (see LowerWaterSurfaceOpenColumns).
     * Only the ones in the chunk of the area and up to LowerWaterSurfaceWallColumns past it are complete.
     */
    std::vector<bool> OpenColumns;

    /**
     * The columns whose ground is at the ceilings of the passages with an entrance near them or higher,
     * e.g. the hill beside the entrance of a tunnel, or a bank higher than the underside of a bridge.
     * A lower surface goes on flat into them as into a wall, and draws only under their ground.
     * The water on them belongs to the surface of the top layer.
     *
     * Passages outside of the area count too (see LowerWaterHighGroundReach), so a column is the same in the areas of all chunks.
     */
    std::vector<bool> HighGroundColumns;

    /** The surfaces that draw something in the chunk. */
    std::vector<LowerWaterSurfaceShape> Surfaces;
};

[[nodiscard]] LowerWaterSurfaceShapes FindLowerWaterSurfaceShapes(const WaterGrids& grids, const LowerWaterLayers& layers, int32_t chunk);

/**
 * @class LowerWaterSurfaceFinder
 * @brief Finds the layers of the surfaces in an area, one surface after the other. It is the part of FindLowerWaterSurfaceShapes for them.
 */
class LowerWaterSurfaceFinder
{
  public:
    /** @param openColumns See LowerWaterSurfaceShapes::OpenColumns. */
    LowerWaterSurfaceFinder(
        const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceArea& area, const std::vector<bool>& openColumns);

  public:
    /** Calls fn(surface) for each surface that draws something in the chunk of the area, with a LowerWaterSurfaceLayer for each column. */
    void ForEachSurface(core::FunctionRef<void(std::span<const LowerWaterSurfaceLayer>)> fn);

  private:
    /** The lower layers of a column. */
    [[nodiscard]] LayerRange GetRange(int32_t index) const;

    /** The place of a lower layer in FoundLayers. */
    [[nodiscard]] std::size_t GetFoundIndex(int32_t index, int32_t layer) const;

    /** The surfaces of the lower layers in the chunk, or in the border, that are in no surface yet. */
    void ForEachSurfaceFrom(bool isInChunk, core::FunctionRef<void(std::span<const LowerWaterSurfaceLayer>)> fn);

    /** Sets Surface to the layers of the surface that a lower layer is in. */
    void FindSurface(int32_t start, int32_t startLayer);

    void Add(int32_t index, const LayerId& id, bool isDrawn);

    void AddLower(int32_t index, const LayerId& id);

    /** Calls fn(next, id) for each column next to one of the surface that has no layer yet, with the layer that the water goes on in. */
    void ForEachNext(int32_t index, core::FunctionRef<void(int32_t, const LayerId&)> fn);

  private:
    const WaterGrids& Grids;
    const LowerWaterLayers& Layers;
    const LowerWaterSurfaceArea& Area;

    /** The open columns of the chunk that no surface draws yet. */
    std::vector<bool> UndrawnOpenColumns;

    /** For each column, the place of its first lower layer in FoundLayers. */
    std::vector<int32_t> FirstLayers;

    /** For each lower layer of the area, whether it is in a surface already. */
    std::vector<bool> FoundLayers;

    std::vector<LowerWaterSurfaceLayer> Surface;

    /** The columns of Surface with a layer, in the order they were found. */
    std::vector<int32_t> FoundColumns;
};
} // namespace fudo::water
