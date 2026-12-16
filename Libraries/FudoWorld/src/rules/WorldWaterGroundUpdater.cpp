// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "WaterGroundUpdater.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

#include "fudo/core/Assert.h"
#include "fudo/core/ChangeTracker.h"
#include "fudo/core/GridAxis.h"

namespace fudo::world::rules
{
namespace
{
/**
 * @struct AxisRange
 * @brief The first and last cells (or chunks) on one axis, with both ends included. Empty if First is above Last.
 */
struct AxisRange
{
    int64_t First = 0;
    int64_t Last = 0;
};

/** The cells covered by a block (e.g. a chunk) that is 2^shift cells wide. */
AxisRange GetCellsOfBlock(int32_t block, int32_t shift)
{
    const int64_t size = int64_t{ 1 } << shift;
    const int64_t first = block * size;
    return AxisRange{ first, first + size - 1 };
}

/** The blocks of 2^shift cells that contain any of the cells. */
AxisRange GetBlocksOfCells(const AxisRange& cells, int32_t shift)
{
    // The right shift rounds toward negative infinity
    return AxisRange{ cells.First >> shift, cells.Last >> shift };
}

AxisRange Intersect(const AxisRange& a, const AxisRange& b)
{
    return AxisRange{ std::max(a.First, b.First), std::min(a.Last, b.Last) };
}

/** Whether the terrain cells in the water columns from first to last are inside the range of cell coordinates. */
bool AreTerrainCellsInRange(int32_t firstColumn, int32_t lastColumn, double cellsPerColumn)
{
    // False for NaN and infinity too, which cellsPerColumn can give for extreme cell sizes
    return core::detail::IsInCellRange(firstColumn * cellsPerColumn) && core::detail::IsInCellRange((lastColumn + 1.0) * cellsPerColumn - 1.0);
}
} // namespace

core::Result<WaterGroundUpdater> WaterGroundUpdater::Create(
    const core::GridSpace& terrainSpace, const core::ColumnSpace& waterSpace, const WaterAreaDesc& area)
{
    if (waterSpace.CellSize < terrainSpace.CellSize)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the columns of the water must not be smaller than the cells of the terrain");
    }

    const double cellsPerColumn = waterSpace.CellSize / terrainSpace.CellSize;
    const int32_t lastLocal = core::GetChunkSizeInCells(waterSpace) - 1;
    const core::ColumnCoord firstColumn = core::ChunkToCell(waterSpace, area.MinChunk);
    const core::ColumnCoord lastColumn = core::ChunkToCell(waterSpace, area.MaxChunk) + core::ColumnCoord{ lastLocal, lastLocal };
    if (!AreTerrainCellsInRange(firstColumn.X, lastColumn.X, cellsPerColumn) || !AreTerrainCellsInRange(firstColumn.Y, lastColumn.Y, cellsPerColumn))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the WaterAreaDesc reaches outside the range of the terrain's cell coordinates");
    }
    return WaterGroundUpdater(terrainSpace, waterSpace, area);
}

WaterGroundUpdater::WaterGroundUpdater(const core::GridSpace& terrainSpace, const core::ColumnSpace& waterSpace, const WaterAreaDesc& area)
    : TerrainSpace(terrainSpace)
    , WaterSpace(waterSpace)
    , Area(area)
    , ColumnShift(std::ilogb(waterSpace.CellSize / terrainSpace.CellSize)) // Exact, since both sizes are powers of two
    , GroundHeights(static_cast<std::size_t>(core::GetCellsPerChunk(waterSpace)))
{
}

void WaterGroundUpdater::Update(const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, sim::Water& water)
{
    ChangedWaterChunks.clear();
    ChangedWaterChunkSet.clear();

    const core::ChangeReadResult result =
        terrainModule.ForEachChangedChunk(LastSeenRevision, [this](const terrain::TerrainChunkChange& change) { NoteTerrainChunk(change.Coord); });
    if (result.NeedsFullRebuild)
    {
        NoteEverything();
    }
    LastSeenRevision = result.Revision;

    for (const core::ColumnChunkCoord& chunk : ChangedWaterChunks)
    {
        CalculateGroundHeights(chunk, terrainModule, materials);
        const core::ValidationResult set = water.SetGroundHeights(chunk, GroundHeights);
        FUDO_ASSERT_MSG(set.IsSuccess(), "every chunk of the area must exist, and the heights are within the limit");
    }
}

void WaterGroundUpdater::NoteTerrainChunk(const core::ChunkCoord& chunk)
{
    const int32_t waterChunkShift = ColumnShift + WaterSpace.ChunkShift;
    const AxisRange waterX = Intersect(
        GetBlocksOfCells(GetCellsOfBlock(chunk.X, TerrainSpace.ChunkShift), waterChunkShift), AxisRange{ Area.MinChunk.X, Area.MaxChunk.X });
    const AxisRange waterY = Intersect(
        GetBlocksOfCells(GetCellsOfBlock(chunk.Y, TerrainSpace.ChunkShift), waterChunkShift), AxisRange{ Area.MinChunk.Y, Area.MaxChunk.Y });
    for (int64_t y = waterY.First; y <= waterY.Last; ++y)
    {
        for (int64_t x = waterX.First; x <= waterX.Last; ++x)
        {
            NoteWaterChunk(core::ColumnChunkCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) });
        }
    }
}

void WaterGroundUpdater::NoteEverything()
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

void WaterGroundUpdater::CalculateGroundHeights(
    const core::ColumnChunkCoord& waterChunk, const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials)
{
    std::fill(GroundHeights.begin(), GroundHeights.end(), Area.FloorHeight);

    // Create checked that the cells of the area fit in int32_t, so the casts below are safe
    const AxisRange cellsX = GetCellsOfBlock(waterChunk.X, ColumnShift + WaterSpace.ChunkShift);
    const AxisRange cellsY = GetCellsOfBlock(waterChunk.Y, ColumnShift + WaterSpace.ChunkShift);
    for (int64_t y = cellsY.First; y <= cellsY.Last; ++y)
    {
        for (int64_t x = cellsX.First; x <= cellsX.Last; ++x)
        {
            const std::optional<double> ground =
                terrainModule.FindGroundHeight(core::ColumnCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) }, materials);
            if (!ground.has_value())
            {
                continue;
            }
            const core::ColumnCoord waterColumn{ static_cast<int32_t>(x >> ColumnShift), static_cast<int32_t>(y >> ColumnShift) };
            float& height = GroundHeights[static_cast<std::size_t>(core::LocalToIndex(WaterSpace, core::CellToLocal(WaterSpace, waterColumn)))];
            // The terrain can be higher than the water accepts
            height = std::max(height, static_cast<float>(std::min(*ground, static_cast<double>(sim::MaxGroundHeight))));
        }
    }
}
} // namespace fudo::world::rules
