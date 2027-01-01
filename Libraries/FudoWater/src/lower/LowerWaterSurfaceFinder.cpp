// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "lower/LowerWaterSurfaceFinder.h"

#include <algorithm>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <limits>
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
namespace
{
/** The layer of the column at index that the water of a layer goes on in, or std::nullopt if there is a wall. */
std::optional<LayerId> FindNextLayer(
    const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceArea& area, const LayerId& from, int32_t index)
{
    const std::optional<LayerId>& top = area.GetTop(index);
    if (!top.has_value())
    {
        return std::nullopt;
    }
    // The lowest of the layers that are open to it, since none has its ceiling at the floor of the other or below it
    return layers.FindLayerOpenTo(grids, from, top->Chunk, top->Column, static_cast<double>(layers.GetSpace(grids, from).Floor));
}

/** Whether a lower layer is open to the top layer of a column. */
bool IsJoinedToLower(const LowerWaterLayers& layers, const LowerWaterSurfaceArea& area, int32_t index)
{
    const std::optional<LayerId>& top = area.GetTop(index);
    return top.has_value() && std::ranges::binary_search(layers.GetChunk(top->Chunk).JoinedColumns, top->Column);
}

/** See LowerWaterSurfaceShapes::OpenColumns. */
std::vector<bool> FindOpenColumns(const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceArea& area)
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
        if (IsJoinedToLower(layers, area, index))
        {
            add(index);
        }
    }

    // --- The ones after them ---
    std::size_t first = 0;
    for (int32_t i = 1; i < LowerWaterSurfaceOpenColumns; ++i)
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

/** See LowerWaterSurfaceShapes::HighGroundColumns. */
std::vector<bool> FindHighGroundColumns(const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceArea& area)
{
    // --- The highest ceiling of the passages near each column ---
    constexpr float NoPassage = -std::numeric_limits<float>::infinity();
    std::vector<float> ceilings(static_cast<std::size_t>(area.GetCount()), NoPassage);
    const core::ColumnChunkCoord middle = grids.Depths.GetChunkCoord(area.GetChunk());
    grids.Depths.ForEachChunkAround(middle, LowerWaterHighGroundReach, [&](int32_t chunk) {
        for (const Pipe& pipe : layers.GetChunk(chunk).Pipes)
        {
            const bool isFromTop = pipe.From.Layer == TopLayer;
            const bool isToTop = pipe.To.Layer == TopLayer;
            // Only the pipes of an entrance, between the top layer and a lower one
            if (isFromTop == isToTop)
            {
                continue;
            }
            const LayerId& open = isFromTop ? pipe.From : pipe.To;
            const LayerId& passage = isFromTop ? pipe.To : pipe.From;
            const float ceiling = layers.GetSpace(grids, passage).Ceiling;
            area.ForEachWithin(grids, open, LowerWaterSurfaceRingCount - 1, [&](int32_t index) {
                float& highest = ceilings[static_cast<std::size_t>(index)];
                highest = std::max(highest, ceiling);
            });
        }
    });

    std::vector<bool> highGroundColumns(ceilings.size());
    for (int32_t index = 0; index < area.GetCount(); ++index)
    {
        const std::optional<LayerId>& top = area.GetTop(index);
        const float ceiling = ceilings[static_cast<std::size_t>(index)];
        if (!top.has_value() || ceiling == NoPassage)
        {
            continue;
        }
        const float ground = layers.GetSpace(grids, *top).Floor;
        highGroundColumns[static_cast<std::size_t>(index)] = ground >= ceiling;
    }
    return highGroundColumns;
}

/** See LowerWaterSurfaceShape::ColumnsNearLower. */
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
} // namespace

LowerWaterSurfaceArea::LowerWaterSurfaceArea(const WaterGrids& grids, int32_t chunk)
    : Chunk(chunk)
    , Size(GetLowerWaterSurfaceSize(grids.Depths.GetSpace()))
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
        const int64_t x = static_cast<int64_t>(first.X) - LowerWaterSurfaceBorder + index % Size;
        const int64_t y = static_cast<int64_t>(first.Y) - LowerWaterSurfaceBorder + index / Size;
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

LowerWaterSurfaceShapes FindLowerWaterSurfaceShapes(const WaterGrids& grids, const LowerWaterLayers& layers, int32_t chunk)
{
    const LowerWaterSurfaceArea area(grids, chunk);
    LowerWaterSurfaceShapes shapes{ area, FindOpenColumns(grids, layers, area), FindHighGroundColumns(grids, layers, area), {} };
    LowerWaterSurfaceFinder finder(grids, layers, area, shapes.OpenColumns);
    finder.ForEachSurface([&](std::span<const LowerWaterSurfaceLayer> surface) {
        shapes.Surfaces.push_back(LowerWaterSurfaceShape{ { surface.begin(), surface.end() }, FindColumnsNearLower(area, surface) });
    });
    return shapes;
}

LowerWaterSurfaceFinder::LowerWaterSurfaceFinder(
    const WaterGrids& grids, const LowerWaterLayers& layers, const LowerWaterSurfaceArea& area, const std::vector<bool>& openColumns)
    : Grids(grids)
    , Layers(layers)
    , Area(area)
    , UndrawnOpenColumns(openColumns)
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

void LowerWaterSurfaceFinder::ForEachSurface(core::FunctionRef<void(std::span<const LowerWaterSurfaceLayer>)> fn)
{
    ForEachSurfaceFrom(true, fn);
    // An entrance in the border can have open water in the chunk
    if (std::ranges::find(UndrawnOpenColumns, true) != UndrawnOpenColumns.end())
    {
        ForEachSurfaceFrom(false, fn);
    }
}

LayerRange LowerWaterSurfaceFinder::GetRange(int32_t index) const
{
    const std::optional<LayerId>& top = Area.GetTop(index);
    return top.has_value() ? GetLayerRange(Layers.GetChunk(top->Chunk), top->Column) : LayerRange{};
}

std::size_t LowerWaterSurfaceFinder::GetFoundIndex(int32_t index, int32_t layer) const
{
    return static_cast<std::size_t>(FirstLayers[static_cast<std::size_t>(index)] + layer - GetRange(index).First);
}

void LowerWaterSurfaceFinder::ForEachSurfaceFrom(bool isInChunk, core::FunctionRef<void(std::span<const LowerWaterSurfaceLayer>)> fn)
{
    struct Start
    {
        // In this order, so the layers with the same floor are in the order of their columns
        auto operator<=>(const Start&) const = default;

        float Floor;
        int32_t Index;
        int32_t Layer;
    };
    std::vector<Start> starts;
    for (int32_t index = 0; index < Area.GetCount(); ++index)
    {
        if (Area.IsInChunk(index) != isInChunk)
        {
            continue;
        }
        const LayerRange range = GetRange(index);
        for (int32_t layer = range.First; layer < range.End; ++layer)
        {
            // A column with lower layers has a top layer too
            const LayerId& top = *Area.GetTop(index);
            const float floor = Layers.GetSpace(Grids, LayerId{ top.Chunk, top.Column, layer }).Floor;
            starts.push_back(Start{ floor, index, layer });
        }
    }

    // From the lowest one up. A surface that starts at a dry shelf in the wall of a cave would take the column from the lake under it,
    // and divide the surface of the lake there
    std::ranges::sort(starts);
    for (const Start& start : starts)
    {
        if (!FoundLayers[GetFoundIndex(start.Index, start.Layer)])
        {
            FindSurface(start.Index, start.Layer);
            fn(std::span<const LowerWaterSurfaceLayer>(Surface));
        }
    }
}

void LowerWaterSurfaceFinder::FindSurface(int32_t start, int32_t startLayer)
{
    Surface.assign(static_cast<std::size_t>(Area.GetCount()), LowerWaterSurfaceLayer{});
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
    std::size_t first = 0;
    for (int32_t ring = 0; ring < LowerWaterSurfaceRingCount; ++ring)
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

void LowerWaterSurfaceFinder::Add(int32_t index, const LayerId& id, bool isDrawn)
{
    Surface[static_cast<std::size_t>(index)] = LowerWaterSurfaceLayer{ id, isDrawn };
    FoundColumns.push_back(index);
}

void LowerWaterSurfaceFinder::AddLower(int32_t index, const LayerId& id)
{
    FoundLayers[GetFoundIndex(index, id.Layer)] = true;
    Add(index, id, Area.IsInChunk(index));
}

void LowerWaterSurfaceFinder::ForEachNext(int32_t index, core::FunctionRef<void(int32_t, const LayerId&)> fn)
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
} // namespace fudo::water
