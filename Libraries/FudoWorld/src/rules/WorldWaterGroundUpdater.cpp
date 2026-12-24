// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "WaterGroundUpdater.h"

#include <algorithm>
#include <cstddef>
#include <optional>

#include "fudo/core/base/Assert.h"
#include "fudo/core/grid/ChangeTracker.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/GridOverlap.h"

namespace fudo::world::rules
{
core::Result<WaterGroundUpdater> WaterGroundUpdater::Create(
    const core::GridSpace& terrainSpace, const core::ColumnSpace& waterSpace, const WaterAreaDesc& area)
{
    if (waterSpace.CellSize < terrainSpace.CellSize)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the columns of the water must not be smaller than the cells of the terrain");
    }

    const int32_t lastLocal = core::GetChunkSizeInCells(waterSpace) - 1;
    const core::ColumnCoord firstColumn = core::ChunkToCell(waterSpace, area.MinChunk);
    const core::ColumnCoord lastColumn = core::ChunkToCell(waterSpace, area.MaxChunk) + core::ColumnCoord{ lastLocal, lastLocal };
    if (!core::IsColumnInCellRange(waterSpace, firstColumn, terrainSpace) || !core::IsColumnInCellRange(waterSpace, lastColumn, terrainSpace))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the WaterAreaDesc reaches outside the range of the terrain's cell coordinates");
    }
    return WaterGroundUpdater(terrainSpace, waterSpace, area);
}

WaterGroundUpdater::WaterGroundUpdater(const core::GridSpace& terrainSpace, const core::ColumnSpace& waterSpace, const WaterAreaDesc& area)
    : TerrainSpace(terrainSpace)
    , WaterSpace(waterSpace)
    , Area(area)
    , GroundHeights(static_cast<std::size_t>(core::GetCellsPerChunk(waterSpace)))
{
}

void WaterGroundUpdater::Update(const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, sim::Water& water)
{
    ChangedWaterChunks.clear();
    ChangedWaterChunkSet.clear();

    const core::ChangeReadResult result =
        terrainModule.ForEachChangedChunk(LastSeenRevision, [this](const terrain::TerrainChunkChange& change) { NoteWaterChunksOver(change.Coord); });
    if (result.NeedsFullRebuild)
    {
        NoteAllWaterChunks();
    }
    LastSeenRevision = result.Revision;

    for (const core::ColumnChunkCoord& chunk : ChangedWaterChunks)
    {
        CalculateGround(chunk, terrainModule, materials);
        const core::ValidationResult set = water.SetGroundHeights(chunk, GroundHeights, LowerLayers);
        FUDO_ASSERT_MSG(set.IsSuccess(), "every chunk of the area must exist, and the heights and layers are in order and within the limit");
    }
}

void WaterGroundUpdater::NoteWaterChunksOver(const core::ChunkCoord& terrainChunk)
{
    const core::ColumnChunkBox waterChunks = core::GetColumnChunksOver(TerrainSpace, terrainChunk, WaterSpace);
    // int64_t, since the last chunk can be the largest int32_t
    const int64_t lastX = std::min(waterChunks.Max.X, Area.MaxChunk.X);
    const int64_t lastY = std::min(waterChunks.Max.Y, Area.MaxChunk.Y);
    for (int64_t y = std::max(waterChunks.Min.Y, Area.MinChunk.Y); y <= lastY; ++y)
    {
        for (int64_t x = std::max(waterChunks.Min.X, Area.MinChunk.X); x <= lastX; ++x)
        {
            NoteWaterChunk(core::ColumnChunkCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) });
        }
    }
}

void WaterGroundUpdater::NoteAllWaterChunks()
{
    for (int64_t y = Area.MinChunk.Y; y <= Area.MaxChunk.Y; ++y)
    {
        for (int64_t x = Area.MinChunk.X; x <= Area.MaxChunk.X; ++x)
        {
            NoteWaterChunk(core::ColumnChunkCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) });
        }
    }
}

void WaterGroundUpdater::NoteWaterChunk(const core::ColumnChunkCoord& chunk)
{
    if (ChangedWaterChunkSet.insert(chunk).second)
    {
        ChangedWaterChunks.push_back(chunk);
    }
}

void WaterGroundUpdater::CalculateGround(
    const core::ColumnChunkCoord& waterChunk, const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials)
{
    // The terrain can be higher than the water accepts
    const auto toWaterHeight = [this](double height) {
        return static_cast<float>(std::clamp(height, static_cast<double>(Area.FloorHeight), static_cast<double>(sim::MaxGroundHeight)));
    };

    LowerLayers.clear();
    const core::ColumnCoord firstColumn = core::ChunkToCell(WaterSpace, waterChunk);
    for (std::size_t i = 0; i < GroundHeights.size(); ++i)
    {
        const core::ColumnCoord column = firstColumn + core::IndexToLocal(WaterSpace, static_cast<int32_t>(i));
        // Create checked that the cells of the area fit in int32_t
        const core::ColumnBox cells = core::GetCellsInColumn(WaterSpace, column, TerrainSpace);
        GroundHeights[i] = Area.FloorHeight;
        bool isHighest = true;
        terrainModule.ForEachGap(cells, materials, [&](const terrain::TerrainGap& gap) {
            const float floor = toWaterHeight(gap.Floor);
            if (isHighest)
            {
                GroundHeights[i] = floor;
                isHighest = false;
                return;
            }
            // No height is left of a gap that is completely below the floor of the area or above the limit
            const float ceiling = toWaterHeight(gap.Ceiling);
            if (floor < ceiling)
            {
                LowerLayers.push_back(sim::LowerWaterLayer{ static_cast<int32_t>(i), floor, ceiling });
            }
        });
    }
}
} // namespace fudo::world::rules
