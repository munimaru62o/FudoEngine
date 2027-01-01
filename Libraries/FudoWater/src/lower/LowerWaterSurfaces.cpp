// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "lower/LowerWaterSurfaces.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <vector>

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
constexpr HeightRange WholeColumnHeights{ -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() };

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
 * Makes the wet high ground of the surface count as walls too, e.g. a hill in the rain (see LowerWaterSurfaceShapes::HighGroundColumns).
 * If not, the surface would climb onto it in the walls of the passage. The surface of the top layer has the water on it.
 * It stays where the open water next to it is higher than the ground, since it is the same water then.
 *
 * @param shapes         The ones that the surface is from.
 * @param leveledColumns From SetWater. The new walls are taken out of it.
 */
void RemoveWaterOnHighGround(const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceShapes& shapes,
    std::span<const LowerWaterSurfaceLayer> surface, std::vector<bool>& leveledColumns, std::span<LowerWaterSurfaceColumn> columns)
{
    const LowerWaterSurfaceArea& area = shapes.Area;
    std::vector<bool> highGround(surface.size());
    std::vector<int32_t> openWater;
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const std::size_t i = static_cast<std::size_t>(index);
        if (!leveledColumns[i] || surface[i].Id->Layer != TopLayer)
        {
            continue;
        }
        if (shapes.HighGroundColumns[i])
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
    // The columns that got their level last, in the order of their indices.
    // Only these have to be gone around: the walls next to the ones before them have a level already
    std::vector<int32_t> leveled;
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        if (leveledColumns[static_cast<std::size_t>(index)])
        {
            leveled.push_back(index);
        }
    }

    // For each wall, of the columns around it with a level
    std::vector<float> levelSums(columns.size());
    std::vector<int32_t> levelCounts(columns.size());
    std::vector<int32_t> walls;
    // The surface is not seen further in the walls
    for (int32_t i = 0; i < LowerWaterSurfaceWallColumns; ++i)
    {
        walls.clear();
        for (const int32_t index : leveled)
        {
            const float level = columns[static_cast<std::size_t>(index)].Level;
            area.ForEachAround(index, [&](int32_t around) {
                const std::size_t wall = static_cast<std::size_t>(around);
                if (leveledColumns[wall])
                {
                    return;
                }
                if (levelCounts[wall] == 0)
                {
                    walls.push_back(around);
                }
                levelSums[wall] += level;
                ++levelCounts[wall];
            });
        }
        // The next walls add these levels up in the order of the columns, so the rounding does not depend on how the walls were found
        std::ranges::sort(walls);
        for (const int32_t index : walls)
        {
            const std::size_t wall = static_cast<std::size_t>(index);
            columns[wall].Level = levelSums[wall] / static_cast<float>(levelCounts[wall]);
            leveledColumns[wall] = true;
        }
        std::swap(leveled, walls);
    }
}

/**
 * The heights of the layers under a layer in its column, up to the highest ceiling.
 * Without an end below, since their surfaces go on flat in the ground between and under them too.
 * None if it is the lowest one.
 */
HeightRange GetHeightsUnder(const WaterGrids& grids, const LowerWaterLayers& layers, const LayerId& id)
{
    const LayerRange range = GetLayerRange(layers.GetChunk(id.Chunk), id.Column);
    // The layers of a column go down from range.First, and the top layer is over all of them
    const int32_t next = id.Layer == TopLayer ? range.First : id.Layer + 1;
    if (next >= range.End)
    {
        return HeightRange{};
    }
    return HeightRange{ WholeColumnHeights.Floor, layers.GetSpace(grids, LayerId{ id.Chunk, id.Column, next }).Ceiling };
}

/**
 * Whether the surface is the one that goes on flat into a dry column next to the water, e.g. a wall.
 * Several can have the same level there: those of the chunks around it, and one that has the water next to it only for its values.
 * It is one that draws some of the nearest water: that of the chunk of the column if it does, or else of the chunk with the smallest coordinate.
 * The surfaces of the other chunks come to the same answer from their own areas.
 *
 * @param columns With the water from SetWater.
 */
bool GoesOnInto(const WaterGrids& grids, const LowerWaterSurfaceArea& area, std::span<const LowerWaterSurfaceLayer> surface,
    std::span<const LowerWaterSurfaceColumn> columns, int32_t dryColumn)
{
    // The mesh of a chunk covers only the near half of the columns furthest from it, so nearer water comes first
    const int32_t dryChunk = area.GetTop(dryColumn)->Chunk;
    const core::ColumnChunkCoord ownCoord = grids.Depths.GetChunkCoord(area.GetChunk());
    int32_t nearest = std::numeric_limits<int32_t>::max();
    bool hasOwnWater = false;
    bool isOfOtherChunk = false;
    area.ForEachAround(dryColumn, LowerWaterSurfaceWallColumns, [&](int32_t around) {
        const LowerWaterSurfaceLayer& layer = surface[static_cast<std::size_t>(around)];
        const int32_t distance = area.GetSquaredDistance(dryColumn, around);
        const bool isLowerLayer = layer.Id.has_value() && layer.Id->Layer != TopLayer;
        if (distance > nearest || !isLowerLayer || !IsWet(columns[static_cast<std::size_t>(around)].Depth))
        {
            return;
        }
        if (distance < nearest)
        {
            nearest = distance;
            hasOwnWater = false;
            isOfOtherChunk = false;
        }
        hasOwnWater = hasOwnWater || layer.IsDrawn;
        const int32_t chunk = layer.Id->Chunk;
        if (chunk != area.GetChunk() && area.GetChunk() != dryChunk)
        {
            const core::ColumnChunkCoord coord = grids.Depths.GetChunkCoord(chunk);
            const bool isBefore = coord.Y < ownCoord.Y || (coord.Y == ownCoord.Y && coord.X < ownCoord.X);
            isOfOtherChunk = isOfOtherChunk || chunk == dryChunk || isBefore;
        }
    });
    const bool hasWater = nearest != std::numeric_limits<int32_t>::max();
    return !hasWater || (hasOwnWater && !isOfOtherChunk);
}

/**
 * Sets the heights that other surfaces draw at in each column. The levels must be set already, also in the walls.
 * OwnHeights are only those of the layer, and in a wall only the level. DivideOwnHeights adds the ground around them.
 *
 * @param shapes         The ones that the surface is from.
 * @param leveledColumns From SetWater.
 */
void SetHeights(const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceShapes& shapes, const LowerWaterSurfaceShape& surface,
    const std::vector<bool>& leveledColumns, std::span<LowerWaterSurfaceColumn> columns)
{
    const LowerWaterSurfaceArea& area = shapes.Area;
    const std::vector<bool>& nearColumns = surface.ColumnsNearLower;
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const LowerWaterSurfaceLayer& layer = surface.Layers[static_cast<std::size_t>(index)];
        const std::optional<LayerId>& top = area.GetTop(index);
        if (!top.has_value())
        {
            continue;
        }
        LowerWaterSurfaceColumn& column = columns[static_cast<std::size_t>(index)];
        const bool isWall = !leveledColumns[static_cast<std::size_t>(index)];
        if (layer.IsDrawn && layer.Id->Layer == TopLayer && shapes.HighGroundColumns[static_cast<std::size_t>(index)])
        {
            // Only under the ground, as in a wall. The surface of the top layer draws the water on it
            column.OtherHeights = layers.GetSpace(grids, *layer.Id);
            const LayerId other = layers.FindLayer(top->Chunk, top->Column, static_cast<double>(column.Level));
            const HeightRange space = layers.GetSpace(grids, other);
            if (isWall && other.Layer != TopLayer && space.Floor <= column.Level && column.Level <= space.Ceiling)
            {
                // Not in the ground, but in a cave under it that has its own surface
                column.OtherHeights = WholeColumnHeights;
            }
            if (isWall && nearColumns[static_cast<std::size_t>(index)])
            {
                column.OwnHeights = HeightRange{ column.Level, column.Level };
            }
            continue;
        }
        if (layer.IsDrawn)
        {
            column.OwnHeights = layers.GetSpace(grids, *layer.Id);
            // Where the layer is dry, the surface goes on flat under its floor, at the level of the water next to it.
            // That can be in another space there, e.g. from a shelf in the wall of a cave over the lake that goes on under the shelf
            column.OtherHeights = GetHeightsUnder(grids, layers, *layer.Id);
            const bool isDryLayer = layer.Id->Layer != TopLayer && !IsWet(column.Depth);
            if (isDryLayer && !GoesOnInto(grids, area, surface.Layers, columns, index))
            {
                column.OtherHeights = HeightRange{ WholeColumnHeights.Floor, column.OwnHeights.Floor };
            }
            continue;
        }
        // Only if this surface is open to it: a cave deep under an entrance has walls there
        const bool isOpenGround = layer.Id.has_value() && layer.Id->Layer == TopLayer && shapes.OpenColumns[static_cast<std::size_t>(index)];
        if (isOpenGround || !nearColumns[static_cast<std::size_t>(index)])
        {
            // Not a wall of the passage, but the open ground. Another surface goes on flat into it, also where it is dry (e.g. a rock in a river)
            column.OtherHeights = WholeColumnHeights;
            continue;
        }
        if (isWall)
        {
            // Behind a thin wall, there can be another space at the height of this surface
            const LayerId behind = layers.FindLayer(top->Chunk, top->Column, static_cast<double>(column.Level));
            const bool goesOn = GoesOnInto(grids, area, surface.Layers, columns, index);
            column.OtherHeights = goesOn ? layers.GetSpace(grids, behind) : WholeColumnHeights;
            column.OwnHeights = HeightRange{ column.Level, column.Level };
            continue;
        }

        // --- A layer that another surface draws ---
        column.OtherHeights = layers.GetSpace(grids, *layer.Id);
        if (layer.Id->Layer == TopLayer)
        {
            continue;
        }
        // Where it is dry, this surface can be the one that goes on flat under its floor, as in the columns that it draws
        const bool goesOnUnder = !IsWet(column.Depth) && GoesOnInto(grids, area, surface.Layers, columns, index);
        if (goesOnUnder)
        {
            column.OtherHeights.Floor = std::min(column.OtherHeights.Floor, GetHeightsUnder(grids, layers, *layer.Id).Floor);
        }
        else
        {
            column.OtherHeights = WholeColumnHeights;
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
HeightRange GetNearestHeights(
    const HeightRange& own, std::span<const HeightRange> layers, std::span<const HeightRange> surfaces, std::span<const HeightRange> before)
{
    const auto isSame = [&own](const HeightRange& other) { return other.Floor == own.Floor && other.Ceiling == own.Ceiling; };
    const auto isAround = [&own](const HeightRange& other) { return other.Floor <= own.Floor && own.Ceiling <= other.Ceiling; };
    const bool isWall = own.Floor == own.Ceiling;
    if (std::ranges::any_of(before, isSame) || (isWall && std::ranges::any_of(layers, isAround)))
    {
        return HeightRange{};
    }
    HeightRange nearest = WholeColumnHeights;
    for (const std::span<const HeightRange> others : { layers, surfaces })
    {
        for (const HeightRange& other : others)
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
    std::vector<HeightRange> layerHeights;
    std::vector<HeightRange*> ownHeights;
    // Before they are changed
    std::vector<HeightRange> undivided;
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        ownHeights.clear();
        undivided.clear();
        for (std::vector<LowerWaterSurfaceColumn>& columns : surfaces)
        {
            HeightRange& own = columns[static_cast<std::size_t>(index)].OwnHeights;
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
            layerHeights.push_back(layers.GetSpace(grids, id));
        });
        for (std::size_t i = 0; i < ownHeights.size(); ++i)
        {
            const std::span<const HeightRange> before = std::span(undivided).first(i);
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

void LowerWaterSurfaces::RemoveShapesAround(int32_t chunk)
{
    // Here and not in GetShapes, so reading writes only what belongs to its own chunk
    ShapesByChunk.resize(static_cast<std::size_t>(Grids.Depths.GetChunkCount()));
    Grids.Depths.ForEachChunkAround(Grids.Depths.GetChunkCoord(chunk), LowerWaterHighGroundReach, [this](int32_t index) {
        ShapesByChunk[static_cast<std::size_t>(index)].reset();
    });
}

const LowerWaterSurfaceShapes& LowerWaterSurfaces::GetShapes(int32_t chunk) const
{
    std::optional<LowerWaterSurfaceShapes>& shapes = ShapesByChunk[static_cast<std::size_t>(chunk)];
    if (!shapes.has_value())
    {
        shapes = FindLowerWaterSurfaceShapes(Grids, Layers, chunk);
    }
    return *shapes;
}

void LowerWaterSurfaces::ForEachSurface(
    int32_t chunk, core::FunctionRef<WaterLayer(const LayerId&)> getLayer, core::FunctionRef<void(std::span<const LowerWaterSurfaceColumn>)> fn) const
{
    // Without lower layers in the area, the chunk has no lower surface
    if (!Layers.HasLayersAround(Grids, chunk, LowerWaterSurfaceBorder))
    {
        return;
    }
    const LowerWaterSurfaceShapes& shapes = GetShapes(chunk);
    const LowerWaterSurfaceArea& area = shapes.Area;
    if (!HasWater(Grids, Layers, area))
    {
        return;
    }
    std::vector<std::vector<LowerWaterSurfaceColumn>> surfaces;
    for (const LowerWaterSurfaceShape& surface : shapes.Surfaces)
    {
        std::vector<LowerWaterSurfaceColumn> columns(surface.Layers.size());
        std::vector<bool> leveledColumns = SetWater(surface.Layers, columns, getLayer);
        RemoveWaterOnHighGround(Grids, Layers, shapes, surface.Layers, leveledColumns, columns);
        if (!HasWaterToDraw(area, surface.Layers, columns))
        {
            continue;
        }
        FillWallLevels(area, leveledColumns, columns);
        SetHeights(Grids, Layers, shapes, surface, leveledColumns, columns);
        surfaces.push_back(std::move(columns));
    }
    DivideOwnHeights(Grids, Layers, area, surfaces);
    for (const std::vector<LowerWaterSurfaceColumn>& columns : surfaces)
    {
        fn(columns);
    }
}

bool LowerWaterSurfaces::GetHeights(int32_t chunk, std::span<HeightRange> heights) const
{
    std::ranges::fill(heights, HeightRange{});
    // Without lower layers in the area, the chunk has no lower surface
    if (!Layers.HasLayersAround(Grids, chunk, LowerWaterSurfaceBorder))
    {
        return false;
    }
    bool hasHeights = false;
    const LowerWaterSurfaceShapes& shapes = GetShapes(chunk);
    const LowerWaterSurfaceArea& area = shapes.Area;
    // From the surfaces themselves, so the top layer is left out only where one of them really draws it.
    // They can miss an open column: if a cave under it is joined to the passage, the surface of the passage has the cave there
    std::vector<bool> drawnOpenColumns(static_cast<std::size_t>(area.GetCount()));
    for (const LowerWaterSurfaceShape& surface : shapes.Surfaces)
    {
        for (std::size_t i = 0; i < surface.Layers.size(); ++i)
        {
            if (surface.Layers[i].IsDrawn && surface.Layers[i].Id->Layer == TopLayer)
            {
                drawnOpenColumns[i] = true;
            }
        }
    }
    const ChunkLayers& chunkLayers = Layers.GetChunk(chunk);
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        if (!area.IsInChunk(index))
        {
            continue;
        }
        const int32_t column = area.GetTop(index)->Column;
        HeightRange& result = heights[static_cast<std::size_t>(column)];
        if (drawnOpenColumns[static_cast<std::size_t>(index)])
        {
            // The whole column, also below the ground, where the surface goes on flat into the shore
            result = WholeColumnHeights;
            if (shapes.HighGroundColumns[static_cast<std::size_t>(index)])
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
            result = HeightRange{ chunkLayers.Layers[static_cast<std::size_t>(range.End) - 1].Floor,
                chunkLayers.Layers[static_cast<std::size_t>(range.First)].Ceiling };
            hasHeights = true;
        }
    }
    return hasHeights;
}

uint64_t LowerWaterSurfaces::GetRevision(int32_t chunk, std::span<const uint64_t> chunkRevisions) const
{
    uint64_t newest = 0;
    // Further than the area, since the high ground depends on the passages there too
    Grids.Depths.ForEachChunkAround(Grids.Depths.GetChunkCoord(chunk), LowerWaterHighGroundReach, [&](int32_t index) {
        newest = std::max(newest, chunkRevisions[static_cast<std::size_t>(index)]);
    });
    return newest;
}
} // namespace fudo::water
