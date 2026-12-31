// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "lower/LowerWaterSurfaces.h"

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "WaterFlow.h"
#include "WaterGrids.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/LowerWaterSurfaceColumn.h"
#include "fudo/water/WaterLayer.h"
#include "lower/LowerWaterLayers.h"
#include "lower/LowerWaterSurfaceFinder.h"

namespace fudo::water
{
namespace
{
/** All heights of a column, without an end above or below. */
constexpr WaterSurfaceHeights WholeColumnHeights{ -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() };

/** The heights that a layer is open at. */
WaterSurfaceHeights GetLayerHeights(const WaterGrids& grids, const LowerWaterLayers& layers, const LayerId& id)
{
    const HeightRange space = layers.GetSpace(grids, id);
    return WaterSurfaceHeights{ space.Floor, space.Ceiling };
}

/** Calls fn(index) for a chunk and those that its area (LowerWaterSurfaceArea) reaches into. */
template <class Fn>
    requires std::invocable<Fn&, int32_t>
void ForEachChunkInArea(const WaterGrids& grids, int32_t chunk, Fn&& fn)
{
    const int32_t chunkSize = core::GetChunkSizeInCells(grids.Depths.GetSpace());
    const int32_t reach = (LowerWaterSurfaceBorder + chunkSize - 1) / chunkSize;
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
            if (const std::optional<int32_t> found = grids.Depths.FindChunkIndex(*coord); found.has_value())
            {
                std::invoke(fn, *found);
            }
        }
    }
}

/** Whether a chunk or one that its area reaches into has lower layers. If not, it has no lower surface. */
bool HasLayersInArea(const WaterGrids& grids, const LowerWaterLayers& layers, int32_t chunk)
{
    bool hasLayers = false;
    ForEachChunkInArea(grids, chunk, [&](int32_t index) { hasLayers = hasLayers || !layers.GetChunk(index).Layers.empty(); });
    return hasLayers;
}

/** Whether there is water in any layer of a column. */
bool HasWaterInColumn(const WaterGrids& grids, const LowerWaterLayers& layers, int32_t chunk, int32_t column)
{
    const LayerRange range = GetLayerRange(layers.GetChunk(chunk), column);
    bool hasWater = false;
    ForEachLayerUpward(range, [&](int32_t layer) {
        const float depth = layers.GetDepth(grids, LayerId{ chunk, column, layer });
        hasWater = hasWater || IsWet(depth);
    });
    return hasWater;
}

/** Whether there is water anywhere in the area. */
bool HasWater(const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceArea& area)
{
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const std::optional<LayerId>& top = area.GetTop(index);
        if (top.has_value() && HasWaterInColumn(grids, layers, top->Chunk, top->Column))
        {
            return true;
        }
    }
    return false;
}

/**
 * Sets the water of the columns from their layers.
 *
 * @return The columns that have the level of their layer. All others count as walls, and get their level from FillWallLevels.
 *         That is also dry ground next to the open water: it can be a hill over a passage, far above the level to go on flat at.
 */
std::vector<bool> SetWater(std::span<const LowerWaterSurfaceLayer> surface, std::span<LowerWaterSurfaceColumn> columns,
    core::FunctionRef<WaterLayer(const LayerId&)> getLayer)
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

/**
 * Makes the wet high ground of the surface count as walls too, e.g. a hill in the rain (see LowerWaterSurfaceFinder::GetHighGroundColumns).
 * If not, the surface would climb onto it in the walls of the passage. The surface of the top layer has the water on it.
 * It stays where the open water next to it is higher than the ground, since it is the same water then.
 *
 * @param finder         The one that found the surface.
 * @param leveledColumns From SetWater. The new walls are taken out of it.
 */
void RemoveWaterOnHighGround(const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceFinder& finder,
    std::span<const LowerWaterSurfaceLayer> surface, std::vector<bool>& leveledColumns, std::span<LowerWaterSurfaceColumn> columns)
{
    const LowerWaterSurfaceArea& area = finder.GetArea();
    std::vector<bool> highGround(surface.size());
    std::vector<int32_t> openWater;
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const std::size_t i = static_cast<std::size_t>(index);
        if (!leveledColumns[i] || surface[i].Id->Layer != TopLayer)
        {
            continue;
        }
        if (finder.GetHighGroundColumns()[i])
        {
            highGround[i] = true;
        }
        else
        {
            openWater.push_back(index);
        }
    }

    // --- The high ground that the open water goes on over ---
    // It is open water too then, and can be next to more high ground
    for (std::size_t first = 0; first < openWater.size(); ++first)
    {
        const float level = columns[static_cast<std::size_t>(openWater[first])].Level;
        area.ForEachAround(openWater[first], [&](int32_t around) {
            const std::size_t i = static_cast<std::size_t>(around);
            if (highGround[i] && level > layers.GetSpace(grids, *surface[i].Id).Floor)
            {
                highGround[i] = false;
                openWater.push_back(around);
            }
        });
    }

    for (std::size_t i = 0; i < highGround.size(); ++i)
    {
        if (highGround[i])
        {
            columns[i] = LowerWaterSurfaceColumn{};
            leveledColumns[i] = false;
        }
    }
}

/** Whether there is water in a column that the surface draws, or right around one, where it still fades out. */
bool HasWaterToDraw(
    const LowerWaterSurfaceArea& area, std::span<const LowerWaterSurfaceLayer> surface, std::span<const LowerWaterSurfaceColumn> columns)
{
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        if (!surface[static_cast<std::size_t>(index)].IsDrawn)
        {
            continue;
        }
        bool isWet = false;
        area.ForEachAround(index, [&](int32_t around) {
            const float depth = columns[static_cast<std::size_t>(around)].Depth;
            isWet = isWet || IsWet(depth);
        });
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
void FillWallLevels(const LowerWaterSurfaceArea& area, std::vector<bool> leveledColumns, std::span<LowerWaterSurfaceColumn> columns)
{
    std::vector<std::pair<int32_t, float>> filled;
    // The surface is not seen further in the walls
    for (int32_t i = 0; i < LowerWaterSurfaceWallColumns; ++i)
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

/** The columns with a lower layer that the surface draws, and those around them that it goes on into (see LowerWaterSurfaceWallColumns). */
std::vector<bool> FindColumnsNearLower(const LowerWaterSurfaceArea& area, std::span<const LowerWaterSurfaceLayer> surface)
{
    std::vector<bool> nearColumns(surface.size());
    std::vector<int32_t> found;
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const LowerWaterSurfaceLayer& layer = surface[static_cast<std::size_t>(index)];
        if (layer.IsDrawn && layer.Id.has_value() && layer.Id->Layer != TopLayer)
        {
            nearColumns[static_cast<std::size_t>(index)] = true;
            found.push_back(index);
        }
    }
    // Only from the columns that the last round added, so each one is gone around once
    std::size_t first = 0;
    for (int32_t i = 0; i < LowerWaterSurfaceWallColumns; ++i)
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
 * @param finder         The one that found the surface.
 * @param leveledColumns From SetWater.
 */
void SetHeights(const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceFinder& finder,
    std::span<const LowerWaterSurfaceLayer> surface, const std::vector<bool>& leveledColumns, std::span<LowerWaterSurfaceColumn> columns)
{
    const LowerWaterSurfaceArea& area = finder.GetArea();
    const std::vector<bool>& openColumns = finder.GetOpenColumns();
    const std::vector<bool>& highGroundColumns = finder.GetHighGroundColumns();
    const std::vector<bool> nearColumns = FindColumnsNearLower(area, surface);
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const LowerWaterSurfaceLayer& layer = surface[static_cast<std::size_t>(index)];
        const std::optional<LayerId>& top = area.GetTop(index);
        if (!top.has_value())
        {
            continue;
        }
        LowerWaterSurfaceColumn& column = columns[static_cast<std::size_t>(index)];
        const bool isWall = !leveledColumns[static_cast<std::size_t>(index)];
        if (layer.IsDrawn && layer.Id->Layer == TopLayer && highGroundColumns[static_cast<std::size_t>(index)])
        {
            // Only under the ground, as in a wall. The surface of the top layer draws the water on it
            column.OtherHeights = GetLayerHeights(grids, layers, *layer.Id);
            if (isWall && nearColumns[static_cast<std::size_t>(index)])
            {
                column.OwnHeights = WaterSurfaceHeights{ column.Level, column.Level };
            }
            continue;
        }
        if (layer.IsDrawn)
        {
            column.OwnHeights = GetLayerHeights(grids, layers, *layer.Id);
            continue;
        }
        // Only if this surface is open to it: a cave deep under an entrance has walls there
        const bool isOpenGround = layer.Id.has_value() && layer.Id->Layer == TopLayer && openColumns[static_cast<std::size_t>(index)];
        if (isOpenGround || !nearColumns[static_cast<std::size_t>(index)])
        {
            // Not a wall of the passage, but the open ground. Another surface goes on flat into it, also where it is dry (e.g. a rock in a river)
            column.OtherHeights = WholeColumnHeights;
            continue;
        }
        // Behind a thin wall, there can be another space at the height of this surface
        const LayerId other = isWall ? layers.FindLayer(top->Chunk, top->Column, static_cast<double>(column.Level)) : *layer.Id;
        column.OtherHeights = GetLayerHeights(grids, layers, other);
        if (isWall)
        {
            column.OwnHeights = WaterSurfaceHeights{ column.Level, column.Level };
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
WaterSurfaceHeights GetNearestHeights(const WaterSurfaceHeights& own, std::span<const WaterSurfaceHeights> layers,
    std::span<const WaterSurfaceHeights> surfaces, std::span<const WaterSurfaceHeights> before)
{
    const auto isSame = [&own](const WaterSurfaceHeights& other) { return other.Floor == own.Floor && other.Ceiling == own.Ceiling; };
    const auto isAround = [&own](const WaterSurfaceHeights& other) { return other.Floor <= own.Floor && own.Ceiling <= other.Ceiling; };
    const bool isWall = own.Floor == own.Ceiling;
    if (std::ranges::any_of(before, isSame) || (isWall && std::ranges::any_of(layers, isAround)))
    {
        return WaterSurfaceHeights{};
    }
    WaterSurfaceHeights nearest = WholeColumnHeights;
    for (const std::span<const WaterSurfaceHeights> others : { layers, surfaces })
    {
        for (const WaterSurfaceHeights& other : others)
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
 * (see LowerWaterSurfaceColumn::OwnHeights).
 * It needs all surfaces of the area at once, since the walls of one can be next to those of another, e.g. of two tunnels over each other.
 */
void DivideOwnHeights(const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceArea& area,
    std::span<std::vector<LowerWaterSurfaceColumn>> surfaces)
{
    std::vector<WaterSurfaceHeights> layerHeights;
    std::vector<WaterSurfaceHeights*> ownHeights;
    // Before they are changed
    std::vector<WaterSurfaceHeights> undivided;
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        ownHeights.clear();
        undivided.clear();
        for (std::vector<LowerWaterSurfaceColumn>& columns : surfaces)
        {
            WaterSurfaceHeights& own = columns[static_cast<std::size_t>(index)].OwnHeights;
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
        const LayerRange range = GetLayerRange(layers.GetChunk(top.Chunk), top.Column);
        ForEachLayerUpward(range, [&](int32_t layer) {
            const LayerId id{ top.Chunk, top.Column, layer };
            layerHeights.push_back(GetLayerHeights(grids, layers, id));
        });
        for (std::size_t i = 0; i < ownHeights.size(); ++i)
        {
            const std::span<const WaterSurfaceHeights> before = std::span(undivided).first(i);
            *ownHeights[i] = GetNearestHeights(undivided[i], layerHeights, undivided, before);
        }
    }
}
} // namespace

LowerWaterSurfaces::LowerWaterSurfaces(const WaterGrids& grids, const LowerWaterLayers& layers)
    : Grids(grids)
    , Layers(layers)
{
}

void LowerWaterSurfaces::ForEachSurface(
    int32_t chunk, core::FunctionRef<WaterLayer(const LayerId&)> getLayer, core::FunctionRef<void(std::span<const LowerWaterSurfaceColumn>)> fn) const
{
    if (!HasLayersInArea(Grids, Layers, chunk))
    {
        return;
    }
    const LowerWaterSurfaceArea area(Grids, chunk);
    if (!HasWater(Grids, Layers, area))
    {
        return;
    }
    std::vector<std::vector<LowerWaterSurfaceColumn>> surfaces;
    LowerWaterSurfaceFinder finder(Grids, Layers, area);
    finder.ForEachSurface([&](std::span<const LowerWaterSurfaceLayer> surface) {
        std::vector<LowerWaterSurfaceColumn> columns(surface.size());
        std::vector<bool> leveledColumns = SetWater(surface, columns, getLayer);
        RemoveWaterOnHighGround(Grids, Layers, finder, surface, leveledColumns, columns);
        if (!HasWaterToDraw(area, surface, columns))
        {
            return;
        }
        FillWallLevels(area, leveledColumns, columns);
        SetHeights(Grids, Layers, finder, surface, leveledColumns, columns);
        surfaces.push_back(std::move(columns));
    });
    DivideOwnHeights(Grids, Layers, area, surfaces);
    for (const std::vector<LowerWaterSurfaceColumn>& columns : surfaces)
    {
        fn(columns);
    }
}

bool LowerWaterSurfaces::GetHeights(int32_t chunk, std::span<WaterSurfaceHeights> heights) const
{
    std::ranges::fill(heights, WaterSurfaceHeights{});
    if (!HasLayersInArea(Grids, Layers, chunk))
    {
        return false;
    }
    bool hasHeights = false;
    const LowerWaterSurfaceArea area(Grids, chunk);
    // From the surfaces themselves, so the top layer is left out only where one of them really draws it.
    // They can miss an open column: if a cave under it is joined to the passage, the surface of the passage has the cave there
    std::vector<bool> drawnOpenColumns(static_cast<std::size_t>(area.GetCount()));
    LowerWaterSurfaceFinder finder(Grids, Layers, area);
    finder.ForEachSurface([&](std::span<const LowerWaterSurfaceLayer> surface) {
        for (std::size_t i = 0; i < surface.size(); ++i)
        {
            if (surface[i].IsDrawn && surface[i].Id->Layer == TopLayer)
            {
                drawnOpenColumns[i] = true;
            }
        }
    });
    const ChunkLayers& chunkLayers = Layers.GetChunk(chunk);
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        if (!area.IsInChunk(index))
        {
            continue;
        }
        const int32_t column = area.GetTop(index)->Column;
        WaterSurfaceHeights& result = heights[static_cast<std::size_t>(column)];
        if (drawnOpenColumns[static_cast<std::size_t>(index)])
        {
            // The whole column, also below the ground, where the surface goes on flat into the shore
            result = WholeColumnHeights;
            if (finder.GetHighGroundColumns()[static_cast<std::size_t>(index)])
            {
                // Up to the next smaller float than the ground, not the ground itself:
                // the level of very shallow water on it can be the same number, and the surface of the top layer has to draw that
                const float ground = Layers.GetSpace(Grids, *area.GetTop(index)).Floor;
                result.Ceiling = std::nextafter(ground, std::numeric_limits<float>::lowest());
            }
            hasHeights = true;
            continue;
        }
        const LayerRange range = GetLayerRange(chunkLayers, column);
        if (range.First < range.End)
        {
            // From the lowest floor to the highest ceiling. What is between the layers is inside the ground, where nothing is seen
            result = WaterSurfaceHeights{ chunkLayers.Layers[static_cast<std::size_t>(range.End) - 1].Floor,
                chunkLayers.Layers[static_cast<std::size_t>(range.First)].Ceiling };
            hasHeights = true;
        }
    }
    return hasHeights;
}

uint64_t LowerWaterSurfaces::GetRevision(int32_t chunk, std::span<const uint64_t> chunkRevisions) const
{
    uint64_t newest = 0;
    ForEachChunkInArea(Grids, chunk, [&](int32_t index) { newest = std::max(newest, chunkRevisions[static_cast<std::size_t>(index)]); });
    return newest;
}
} // namespace fudo::water
