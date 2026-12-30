// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "LowerSurfaces.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "LowerLayers.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/water/LowerWaterSurface.h"
#include "fudo/sim/water/WaterLayer.h"

namespace fudo::sim::water
{
namespace
{
/**
 * @struct SurfaceLayer
 * @brief The layer of a surface in one column of its area.
 */
struct SurfaceLayer
{
    /** The top layer where the water of the surface goes on in the open. std::nullopt if no layer is open to the surface, e.g. in a wall. */
    std::optional<LayerId> Id;

    /** Whether this surface draws the water of the layer. If not, it only needs the values, and another surface draws it. */
    bool IsDrawn = false;
};

/**
 * @class SurfaceArea
 * @brief The columns of a chunk and LowerSurfaceBorder columns around it, along X first, then Y.
 */
class SurfaceArea
{
  public:
    SurfaceArea(const WaterGrids& grids, int32_t chunk)
        : Size(GetLowerSurfaceSize(grids.Depths.GetSpace()))
        , Tops(static_cast<std::size_t>(Size) * static_cast<std::size_t>(Size))
    {
        const core::ColumnSpace& space = grids.Depths.GetSpace();
        const core::ColumnCoord first = core::ChunkToCell(space, grids.Depths.GetChunkCoord(chunk));
        // Most columns are in the same chunk as the one before, so it is not looked up again
        std::optional<core::ColumnChunkCoord> lastCoord;
        std::optional<int32_t> lastChunk;
        for (int32_t index = 0; index < GetCount(); ++index)
        {
            // int64_t, since the border can go past the largest coordinate. There is no chunk there
            const int64_t x = static_cast<int64_t>(first.X) - LowerSurfaceBorder + index % Size;
            const int64_t y = static_cast<int64_t>(first.Y) - LowerSurfaceBorder + index / Size;
            const std::optional<core::ColumnCoord> column = core::TryMakeCoord<core::ColumnCoord>(x, y);
            if (!column.has_value())
            {
                continue;
            }
            const core::ColumnChunkCoord coord = core::CellToChunk(space, *column);
            if (lastCoord != coord)
            {
                lastCoord = coord;
                lastChunk = grids.Depths.FindChunkIndex(coord);
            }
            if (lastChunk.has_value())
            {
                Tops[static_cast<std::size_t>(index)] = LayerId{ *lastChunk, core::LocalToIndex(space, core::CellToLocal(space, *column)), TopLayer };
            }
        }
    }

  public:
    [[nodiscard]] int32_t GetCount() const { return Size * Size; }

    /** The top layer of a column, or std::nullopt if the column is in no chunk. */
    [[nodiscard]] const std::optional<LayerId>& GetTop(int32_t index) const { return Tops[static_cast<std::size_t>(index)]; }

    /** Whether a column is in the chunk itself, and not in the border. */
    [[nodiscard]] bool IsInChunk(int32_t index) const
    {
        const auto isInside = [this](int32_t place) { return place >= LowerSurfaceBorder && place < Size - LowerSurfaceBorder; };
        return isInside(index % Size) && isInside(index / Size);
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

    /** Calls fn(index) for a column and those around it in the area, also the diagonal ones. */
    template <class Fn>
    void ForEachAround(int32_t index, Fn&& fn) const
    {
        const int32_t x = index % Size;
        const int32_t y = index / Size;
        for (int32_t aroundY = std::max(y - 1, 0); aroundY <= std::min(y + 1, Size - 1); ++aroundY)
        {
            for (int32_t aroundX = std::max(x - 1, 0); aroundX <= std::min(x + 1, Size - 1); ++aroundX)
            {
                fn(aroundY * Size + aroundX);
            }
        }
    }

  private:
    int32_t Size;
    std::vector<std::optional<LayerId>> Tops;
};

/** The layer of the column at index that the water of a layer goes on in, or std::nullopt if there is a wall. */
std::optional<LayerId> FindNextLayer(const WaterGrids& grids, const LowerLayers& layers, const SurfaceArea& area, const LayerId& from, int32_t index)
{
    const std::optional<LayerId>& top = area.GetTop(index);
    if (!top.has_value())
    {
        return std::nullopt;
    }
    // The lowest of the layers that are open to it, since none has its ceiling at the floor of the other or below it
    return layers.FindLayerOpenTo(grids, from, top->Chunk, top->Column, static_cast<double>(layers.GetSpace(grids, from).Floor));
}

/** Whether a chunk or one that its area reaches into has lower layers. If not, it has no lower surface. */
bool HasLayersInArea(const WaterGrids& grids, const LowerLayers& layers, int32_t chunk)
{
    const int32_t chunkSize = core::GetChunkSizeInCells(grids.Depths.GetSpace());
    const int32_t reach = (LowerSurfaceBorder + chunkSize - 1) / chunkSize;
    const core::ColumnChunkCoord middle = grids.Depths.GetChunkCoord(chunk);
    for (int32_t y = -reach; y <= reach; ++y)
    {
        for (int32_t x = -reach; x <= reach; ++x)
        {
            const std::optional<core::ColumnChunkCoord> coord =
                core::TryMakeCoord<core::ColumnChunkCoord>(int64_t{ middle.X } + x, int64_t{ middle.Y } + y);
            if (!coord.has_value())
            {
                continue;
            }
            const std::optional<int32_t> found = grids.Depths.FindChunkIndex(*coord);
            if (found.has_value() && !layers.GetChunk(*found).Layers.empty())
            {
                return true;
            }
        }
    }
    return false;
}

/**
 * The columns of the open water in front of the entrances, that the lower surfaces have to draw (see LowerSurfaceOpenColumns).
 * Only the ones in the chunk of the area and up to 2 columns past it are complete.
 */
std::vector<bool> FindOpenColumns(const WaterGrids& grids, const LowerLayers& layers, const SurfaceArea& area)
{
    std::vector<bool> openColumns(static_cast<std::size_t>(area.GetCount()));
    std::vector<int32_t> found;
    const auto add = [&](int32_t index) {
        openColumns[static_cast<std::size_t>(index)] = true;
        found.push_back(index);
    };

    // --- The ones that a lower layer is open to ---
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const std::optional<LayerId>& top = area.GetTop(index);
        if (top.has_value() && std::ranges::binary_search(layers.GetChunk(top->Chunk).JoinedColumns, top->Column))
        {
            add(index);
        }
    }

    // --- The ones after them ---
    std::size_t first = 0;
    for (int32_t i = 1; i < LowerSurfaceOpenColumns; ++i)
    {
        const std::size_t end = found.size();
        for (; first < end; ++first)
        {
            const LayerId from = *area.GetTop(found[first]);
            area.ForEachSide(found[first], [&](int32_t next) {
                if (openColumns[static_cast<std::size_t>(next)])
                {
                    return;
                }
                // Not the deck of a bridge: there, the water goes on in the layer under it
                if (const std::optional<LayerId> id = FindNextLayer(grids, layers, area, from, next); id.has_value() && id->Layer == TopLayer)
                {
                    add(next);
                }
            });
        }
    }
    return openColumns;
}

/** Whether there is water anywhere in the area. */
bool HasWater(const WaterGrids& grids, const LowerLayers& layers, const SurfaceArea& area)
{
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const std::optional<LayerId>& top = area.GetTop(index);
        if (!top.has_value())
        {
            continue;
        }
        bool isWet = false;
        ForEachLayerUpward(GetLayerRange(layers.GetChunk(top->Chunk), top->Column),
            [&](int32_t layer) { isWet = isWet || IsWet(layers.GetDepth(grids, LayerId{ top->Chunk, top->Column, layer })); });
        if (isWet)
        {
            return true;
        }
    }
    return false;
}

/**
 * @class SurfaceFinder
 * @brief Finds the layers of the surfaces in an area, one surface after the other.
 */
class SurfaceFinder
{
  public:
    SurfaceFinder(const WaterGrids& grids, const LowerLayers& layers, const SurfaceArea& area)
        : Grids(grids)
        , Layers(layers)
        , Area(area)
        , OpenColumns(FindOpenColumns(grids, layers, area))
        , UndrawnOpenColumns(OpenColumns)
        , FirstLayers(static_cast<std::size_t>(area.GetCount()))
    {
        int32_t layerCount = 0;
        for (int32_t index = 0; index < area.GetCount(); ++index)
        {
            FirstLayers[static_cast<std::size_t>(index)] = layerCount;
            const LayerRange range = GetRange(index);
            layerCount += range.End - range.First;
            if (!area.IsInChunk(index))
            {
                UndrawnOpenColumns[static_cast<std::size_t>(index)] = false;
            }
        }
        FoundLayers.resize(static_cast<std::size_t>(layerCount));
    }

  public:
    /** See FindOpenColumns. */
    [[nodiscard]] const std::vector<bool>& GetOpenColumns() const { return OpenColumns; }

    /** Calls fn(surface) for each surface that draws something in the chunk of the area, with a SurfaceLayer for each column. */
    template <class Fn>
    void ForEachSurface(Fn&& fn)
    {
        ForEachSurfaceFrom(true, fn);
        // An entrance in the border can have open water in the chunk
        if (std::ranges::find(UndrawnOpenColumns, true) != UndrawnOpenColumns.end())
        {
            ForEachSurfaceFrom(false, fn);
        }
    }

  private:
    /** The lower layers of a column. */
    [[nodiscard]] LayerRange GetRange(int32_t index) const
    {
        const std::optional<LayerId>& top = Area.GetTop(index);
        return top.has_value() ? GetLayerRange(Layers.GetChunk(top->Chunk), top->Column) : LayerRange{};
    }

    /** The place of a lower layer in FoundLayers. */
    [[nodiscard]] std::size_t GetFoundIndex(int32_t index, int32_t layer) const
    {
        return static_cast<std::size_t>(FirstLayers[static_cast<std::size_t>(index)] + layer - GetRange(index).First);
    }

    /** The surfaces of the lower layers in the chunk, or in the border, that are in no surface yet. */
    template <class Fn>
    void ForEachSurfaceFrom(bool isInChunk, Fn& fn)
    {
        for (int32_t index = 0; index < Area.GetCount(); ++index)
        {
            if (Area.IsInChunk(index) != isInChunk)
            {
                continue;
            }
            const LayerRange range = GetRange(index);
            for (int32_t layer = range.First; layer < range.End; ++layer)
            {
                if (!FoundLayers[GetFoundIndex(index, layer)])
                {
                    FindSurface(index, layer);
                    fn(std::span<const SurfaceLayer>(Surface));
                }
            }
        }
    }

    /** Sets Surface to the layers of the surface that a lower layer is in. */
    void FindSurface(int32_t start, int32_t startLayer)
    {
        Surface.assign(static_cast<std::size_t>(Area.GetCount()), SurfaceLayer{});
        FoundColumns.clear();

        // --- The lower layers that the water can pass between ---
        // Not over top layers: from there, the ground over a passage could take the column before the passage does
        AddLower(start, LayerId{ Area.GetTop(start)->Chunk, Area.GetTop(start)->Column, startLayer });
        for (std::size_t i = 0; i < FoundColumns.size(); ++i)
        {
            ForEachNext(FoundColumns[i], [&](int32_t next, const LayerId& id) {
                const bool isDrawnAlready = Area.IsInChunk(next) && id.Layer != TopLayer && FoundLayers[GetFoundIndex(next, id.Layer)];
                if (id.Layer != TopLayer && !isDrawnAlready)
                {
                    AddLower(next, id);
                }
            });
        }

        // --- The open water that it draws, and the layers around that for their values only ---
        // A vertex next to the last drawn column reads up to 2 columns further
        constexpr int32_t RingCount = LowerSurfaceOpenColumns + 3;
        std::size_t first = 0;
        for (int32_t ring = 0; ring < RingCount; ++ring)
        {
            const std::size_t end = FoundColumns.size();
            for (; first < end; ++first)
            {
                ForEachNext(FoundColumns[first], [&](int32_t next, const LayerId& id) {
                    const bool isDrawn = id.Layer == TopLayer && UndrawnOpenColumns[static_cast<std::size_t>(next)];
                    if (isDrawn)
                    {
                        UndrawnOpenColumns[static_cast<std::size_t>(next)] = false;
                    }
                    Add(next, id, isDrawn);
                });
            }
        }
    }

    void Add(int32_t index, const LayerId& id, bool isDrawn)
    {
        Surface[static_cast<std::size_t>(index)] = SurfaceLayer{ id, isDrawn };
        FoundColumns.push_back(index);
    }

    void AddLower(int32_t index, const LayerId& id)
    {
        FoundLayers[GetFoundIndex(index, id.Layer)] = true;
        Add(index, id, Area.IsInChunk(index));
    }

    /** Calls fn(next, id) for each column next to one of the surface that has no layer yet, with the layer that the water goes on in. */
    template <class Fn>
    void ForEachNext(int32_t index, Fn&& fn)
    {
        const LayerId from = *Surface[static_cast<std::size_t>(index)].Id;
        Area.ForEachSide(index, [&](int32_t next) {
            // One layer for each column. Another one, e.g. where a passage goes over itself, gets a surface of its own
            if (Surface[static_cast<std::size_t>(next)].Id.has_value())
            {
                return;
            }
            if (const std::optional<LayerId> id = FindNextLayer(Grids, Layers, Area, from, next); id.has_value())
            {
                fn(next, *id);
            }
        });
    }

  private:
    const WaterGrids& Grids;
    const LowerLayers& Layers;
    const SurfaceArea& Area;

    std::vector<bool> OpenColumns;

    /** The open columns of the chunk that no surface draws yet. */
    std::vector<bool> UndrawnOpenColumns;

    /** For each column, the place of its first lower layer in FoundLayers. */
    std::vector<int32_t> FirstLayers;

    /** For each lower layer of the area, whether it is in a surface already. */
    std::vector<bool> FoundLayers;

    std::vector<SurfaceLayer> Surface;

    /** The columns of Surface with a layer, in the order they were found. */
    std::vector<int32_t> FoundColumns;
};

/**
 * Sets the water of the columns from their layers.
 *
 * @return The columns that have the level of their layer. All others count as walls, and get their level from FillWallLevels.
 *         That is also dry ground next to the open water: it can be a hill over a passage, far above the level to go on flat at.
 */
std::vector<bool> SetWater(
    std::span<const SurfaceLayer> surface, std::span<LowerSurfaceColumn> columns, core::FunctionRef<WaterLayer(const LayerId&)> getLayer)
{
    std::vector<bool> leveledColumns(surface.size());
    for (std::size_t i = 0; i < surface.size(); ++i)
    {
        if (!surface[i].Id.has_value())
        {
            continue;
        }
        const WaterLayer water = getLayer(*surface[i].Id);
        const bool isDryGround = surface[i].Id->Layer == TopLayer && !IsWet(water.Depth);
        if (isDryGround)
        {
            continue;
        }
        const float depth = GetFilledHeight(water);
        columns[i].Level = water.Floor + depth;
        columns[i].Depth = depth;
        columns[i].Velocity = water.Velocity;
        leveledColumns[i] = true;
    }
    return leveledColumns;
}

/** Whether there is water in a column that the surface draws, or right around one, where it still fades out. */
bool HasWaterToDraw(const SurfaceArea& area, std::span<const SurfaceLayer> surface, std::span<const LowerSurfaceColumn> columns)
{
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        if (!surface[static_cast<std::size_t>(index)].IsDrawn)
        {
            continue;
        }
        bool isWet = false;
        area.ForEachAround(index, [&](int32_t around) { isWet = isWet || IsWet(columns[static_cast<std::size_t>(around)].Depth); });
        if (isWet)
        {
            return true;
        }
    }
    return false;
}

/**
 * Gives the columns in walls a level from the columns around them, so the surface goes on flat into the walls.
 *
 * @param leveledColumns From SetWater. A copy, since the columns that get a level are added to it.
 */
void FillWallLevels(const SurfaceArea& area, std::vector<bool> leveledColumns, std::span<LowerSurfaceColumn> columns)
{
    // A mesh fades out over the 2 columns next to the water. The others are not seen
    constexpr int32_t FilledColumns = 2;
    std::vector<std::pair<int32_t, float>> filled;
    for (int32_t i = 0; i < FilledColumns; ++i)
    {
        filled.clear();
        for (int32_t index = 0; index < area.GetCount(); ++index)
        {
            if (leveledColumns[static_cast<std::size_t>(index)])
            {
                continue;
            }
            float sum = 0.0f;
            int32_t count = 0;
            area.ForEachAround(index, [&](int32_t around) {
                if (leveledColumns[static_cast<std::size_t>(around)])
                {
                    sum += columns[static_cast<std::size_t>(around)].Level;
                    ++count;
                }
            });
            if (count > 0)
            {
                filled.emplace_back(index, sum / static_cast<float>(count));
            }
        }
        // Only after all were found, so the result does not depend on the order of the columns
        for (const auto& [index, level] : filled)
        {
            columns[static_cast<std::size_t>(index)].Level = level;
            leveledColumns[static_cast<std::size_t>(index)] = true;
        }
    }
}

/** The columns with a lower layer that the surface draws, and up to 2 columns around them: how far the surface goes on into the walls. */
std::vector<bool> FindColumnsNearLower(const SurfaceArea& area, std::span<const SurfaceLayer> surface)
{
    constexpr int32_t ColumnsIntoWall = 2;
    std::vector<bool> nearColumns(surface.size());
    std::vector<int32_t> found;
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const SurfaceLayer& layer = surface[static_cast<std::size_t>(index)];
        if (layer.IsDrawn && layer.Id.has_value() && layer.Id->Layer != TopLayer)
        {
            nearColumns[static_cast<std::size_t>(index)] = true;
            found.push_back(index);
        }
    }
    // Only from the columns that the last round added, so each one is gone around once
    std::size_t first = 0;
    for (int32_t i = 0; i < ColumnsIntoWall; ++i)
    {
        const std::size_t end = found.size();
        for (; first < end; ++first)
        {
            area.ForEachAround(found[first], [&](int32_t around) {
                if (!nearColumns[static_cast<std::size_t>(around)])
                {
                    nearColumns[static_cast<std::size_t>(around)] = true;
                    found.push_back(around);
                }
            });
        }
    }
    return nearColumns;
}

/**
 * Sets the heights that other surfaces draw at in each column. The levels must be set already, also in the walls.
 * OwnHeights are only those of the layer, and in a wall only the level. DivideOwnHeights adds the ground around them.
 *
 * @param openColumns    See FindOpenColumns.
 * @param leveledColumns From SetWater.
 */
void SetHeights(const WaterGrids& grids, const LowerLayers& layers, const SurfaceArea& area, const std::vector<bool>& openColumns,
    std::span<const SurfaceLayer> surface, const std::vector<bool>& leveledColumns, std::span<LowerSurfaceColumn> columns)
{
    const std::vector<bool> nearColumns = FindColumnsNearLower(area, surface);
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const SurfaceLayer& layer = surface[static_cast<std::size_t>(index)];
        const std::optional<LayerId>& top = area.GetTop(index);
        if (!top.has_value())
        {
            continue;
        }
        LowerSurfaceColumn& column = columns[static_cast<std::size_t>(index)];
        if (layer.IsDrawn)
        {
            const HeightRange own = layers.GetSpace(grids, *layer.Id);
            column.OwnHeights = SurfaceHeights{ own.Floor, own.Ceiling };
            continue;
        }
        // Only if this surface is open to it: a cave deep under an entrance has walls there
        const bool isOpenGround = layer.Id.has_value() && layer.Id->Layer == TopLayer && openColumns[static_cast<std::size_t>(index)];
        if (isOpenGround || !nearColumns[static_cast<std::size_t>(index)])
        {
            // Not a wall of the passage, but the open ground. Another surface goes on flat into it, also where it is dry (e.g. a rock in a river)
            column.OtherHeights = SurfaceHeights{ -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() };
            continue;
        }
        // Behind a thin wall, there can be another space at the height of this surface
        const bool isWall = !leveledColumns[static_cast<std::size_t>(index)];
        const LayerId other = isWall ? layers.FindLayer(top->Chunk, top->Column, static_cast<double>(column.Level)) : *layer.Id;
        const HeightRange space = layers.GetSpace(grids, other);
        column.OtherHeights = SurfaceHeights{ space.Floor, space.Ceiling };
        if (isWall)
        {
            column.OwnHeights = SurfaceHeights{ column.Level, column.Level };
        }
    }
}

/**
 * The heights nearer to own than to anything else in the column. Without an end where nothing else is over or under it.
 * None for a level in a wall that is in a layer, and if another surface before this one has the same heights,
 * e.g. the walls of two tunnels next to each other with the same level.
 *
 * @param layers   The heights of all layers of the column.
 * @param surfaces The heights of all surfaces in the column: of a layer, or a level in a wall (Floor and Ceiling are the same).
 * @param before   Those of surfaces that come before own.
 */
SurfaceHeights GetNearestHeights(const SurfaceHeights& own, std::span<const SurfaceHeights> layers, std::span<const SurfaceHeights> surfaces,
    std::span<const SurfaceHeights> before)
{
    const auto isSame = [&own](const SurfaceHeights& other) { return other.Floor == own.Floor && other.Ceiling == own.Ceiling; };
    const auto isAround = [&own](const SurfaceHeights& other) { return other.Floor <= own.Floor && own.Ceiling <= other.Ceiling; };
    const bool isWall = own.Floor == own.Ceiling;
    if (std::ranges::any_of(before, isSame) || (isWall && std::ranges::any_of(layers, isAround)))
    {
        return SurfaceHeights{};
    }
    SurfaceHeights nearest{ -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() };
    for (const std::span<const SurfaceHeights> others : { layers, surfaces })
    {
        for (const SurfaceHeights& other : others)
        {
            if (other.Ceiling < own.Floor)
            {
                nearest.Floor = std::max(nearest.Floor, std::midpoint(other.Ceiling, own.Floor));
            }
            else if (other.Floor > own.Ceiling)
            {
                nearest.Ceiling = std::min(nearest.Ceiling, std::midpoint(own.Ceiling, other.Floor));
            }
        }
    }
    return nearest;
}

/**
 * Divides the ground in each column between the surfaces: a place belongs to the nearest layer or level in a wall
 * (see LowerSurfaceColumn::OwnHeights).
 * It needs all surfaces of the area at once, since the walls of one can be next to those of another, e.g. of two tunnels over each other.
 */
void DivideOwnHeights(
    const WaterGrids& grids, const LowerLayers& layers, const SurfaceArea& area, std::span<std::vector<LowerSurfaceColumn>> surfaces)
{
    std::vector<SurfaceHeights> layerHeights;
    std::vector<SurfaceHeights*> ownHeights;
    // Before they are changed
    std::vector<SurfaceHeights> undivided;
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        ownHeights.clear();
        undivided.clear();
        for (std::vector<LowerSurfaceColumn>& columns : surfaces)
        {
            SurfaceHeights& own = columns[static_cast<std::size_t>(index)].OwnHeights;
            if (own.Floor <= own.Ceiling)
            {
                ownHeights.push_back(&own);
                undivided.push_back(own);
            }
        }
        if (ownHeights.empty())
        {
            continue;
        }
        const LayerId& top = *area.GetTop(index);
        layerHeights.clear();
        ForEachLayerUpward(GetLayerRange(layers.GetChunk(top.Chunk), top.Column), [&](int32_t layer) {
            const HeightRange space = layers.GetSpace(grids, LayerId{ top.Chunk, top.Column, layer });
            layerHeights.push_back(SurfaceHeights{ space.Floor, space.Ceiling });
        });
        for (std::size_t i = 0; i < ownHeights.size(); ++i)
        {
            const std::span<const SurfaceHeights> before = std::span(undivided).first(i);
            *ownHeights[i] = GetNearestHeights(undivided[i], layerHeights, undivided, before);
        }
    }
}
} // namespace

void ForEachLowerSurface(const WaterGrids& grids, const LowerLayers& layers, int32_t chunk, core::FunctionRef<WaterLayer(const LayerId&)> getLayer,
    core::FunctionRef<void(std::span<const LowerSurfaceColumn>)> fn)
{
    if (!HasLayersInArea(grids, layers, chunk))
    {
        return;
    }
    const SurfaceArea area(grids, chunk);
    if (!HasWater(grids, layers, area))
    {
        return;
    }
    std::vector<std::vector<LowerSurfaceColumn>> surfaces;
    SurfaceFinder finder(grids, layers, area);
    finder.ForEachSurface([&](std::span<const SurfaceLayer> surface) {
        std::vector<LowerSurfaceColumn> columns(surface.size());
        const std::vector<bool> leveledColumns = SetWater(surface, columns, getLayer);
        if (!HasWaterToDraw(area, surface, columns))
        {
            return;
        }
        FillWallLevels(area, leveledColumns, columns);
        SetHeights(grids, layers, area, finder.GetOpenColumns(), surface, leveledColumns, columns);
        surfaces.push_back(std::move(columns));
    });
    DivideOwnHeights(grids, layers, area, surfaces);
    for (const std::vector<LowerSurfaceColumn>& columns : surfaces)
    {
        fn(columns);
    }
}

bool GetLowerSurfaceHeights(const WaterGrids& grids, const LowerLayers& layers, int32_t chunk, std::span<SurfaceHeights> heights)
{
    std::ranges::fill(heights, SurfaceHeights{});
    if (!HasLayersInArea(grids, layers, chunk))
    {
        return false;
    }
    bool hasHeights = false;
    const SurfaceArea area(grids, chunk);
    // From the surfaces themselves, so the top layer is left out only where one of them really draws it.
    // They can miss an open column: if a cave under it is joined to the passage, the surface of the passage has the cave there
    std::vector<bool> drawnOpenColumns(static_cast<std::size_t>(area.GetCount()));
    SurfaceFinder(grids, layers, area).ForEachSurface([&](std::span<const SurfaceLayer> surface) {
        for (std::size_t i = 0; i < surface.size(); ++i)
        {
            if (surface[i].IsDrawn && surface[i].Id->Layer == TopLayer)
            {
                drawnOpenColumns[i] = true;
            }
        }
    });
    const ChunkLayers& chunkLayers = layers.GetChunk(chunk);
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        if (!area.IsInChunk(index))
        {
            continue;
        }
        const int32_t column = area.GetTop(index)->Column;
        SurfaceHeights& result = heights[static_cast<std::size_t>(column)];
        if (drawnOpenColumns[static_cast<std::size_t>(index)])
        {
            // The whole column, also below the ground, where the surface goes on flat into the shore
            result = SurfaceHeights{ -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() };
            hasHeights = true;
            continue;
        }
        const LayerRange range = GetLayerRange(chunkLayers, column);
        if (range.First < range.End)
        {
            // From the lowest floor to the highest ceiling. What is between the layers is inside the ground, where nothing is seen
            result = SurfaceHeights{ chunkLayers.Layers[static_cast<std::size_t>(range.End) - 1].Floor,
                chunkLayers.Layers[static_cast<std::size_t>(range.First)].Ceiling };
            hasHeights = true;
        }
    }
    return hasHeights;
}
} // namespace fudo::sim::water
