// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "rules/WindObstacleUpdater.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <span>

#include "fudo/core/base/Assert.h"
#include "fudo/core/grid/ChangeTracker.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/GridOverlap.h"

namespace fudo::world::rules
{
namespace
{
/**
 * The terrain cells that the face toward + along an axis of a wind cell is seen through:
 * the half of the wind cell next to the face, and the half of the next wind cell.
 * When a wind cell is as large as a terrain cell, it is the whole of both.
 *
 * @param terrainCells The terrain cells in the wind cell.
 */
core::CellBox GetFaceTerrainCells(const core::CellBox& terrainCells, int32_t axis)
{
    const int32_t halfSize = std::max((terrainCells.Max[axis] - terrainCells.Min[axis] + 1) / 2, 1);
    core::CellBox faceCells = terrainCells;
    faceCells.Min[axis] = terrainCells.Max[axis] + 1 - halfSize;
    faceCells.Max[axis] = terrainCells.Max[axis] + halfSize;
    return faceCells;
}
} // namespace

core::Result<WindObstacleUpdater> WindObstacleUpdater::Create(
    const core::GridSpace& terrainSpace, const core::GridSpace& windSpace, const core::CellBox& windCells)
{
    if (windSpace.CellSize < terrainSpace.CellSize)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the cells of the wind must not be smaller than the cells of the terrain");
    }
    // The faces toward + of the last wind cells are seen through half of the cells beyond them
    constexpr int32_t LastCell = std::numeric_limits<int32_t>::max();
    const bool hasCellsBeyond = windCells.Max.X < LastCell && windCells.Max.Y < LastCell && windCells.Max.Z < LastCell;
    if (!core::IsCellInCellRange(windSpace, windCells.Min, terrainSpace)
        || !hasCellsBeyond
        || !core::IsCellInCellRange(windSpace, windCells.Max + core::CellCoord{ 1, 1, 1 }, terrainSpace))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument,
            "the cells of the wind, with one cell beyond them toward +, reach outside the range of the terrain's cell coordinates");
    }
    return WindObstacleUpdater(terrainSpace, windSpace, windCells);
}

WindObstacleUpdater::WindObstacleUpdater(const core::GridSpace& terrainSpace, const core::GridSpace& windSpace, const core::CellBox& windCells)
    : TerrainSpace(terrainSpace)
    , WindSpace(windSpace)
    , WindLayout(windCells)
    , IsWindCellChanged(static_cast<std::size_t>(WindLayout.GetCellCount()), 0)
{
}

void WindObstacleUpdater::Update(const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, wind::Wind& wind)
{
    const core::ChangeReadResult result =
        terrainModule.ForEachChangedChunk(LastSeenRevision, [this](const terrain::TerrainChunkChange& change) { NoteWindCellsOver(change.Coord); });
    if (result.NeedsFullRebuild)
    {
        NoteWindCells(WindLayout.GetCells());
    }
    LastSeenRevision = result.Revision;

    for (const core::CellCoord& windCell : ChangedWindCells)
    {
        const wind::WindObstacle obstacle = CalculateObstacle(windCell, terrainModule, materials);
        const core::ValidationResult set = wind.SetObstacles(core::CellBox{ windCell, windCell }, std::span(&obstacle, 1));
        FUDO_ASSERT_MSG(set.IsSuccess(), "every noted cell must be in the wind, and the shares are from 0 to 1");
    }
    ClearNotedWindCells();
}

void WindObstacleUpdater::NoteWindCellsOver(const core::ChunkCoord& terrainChunk)
{
    core::CellBox windCells = core::GetCellsOverChunk(TerrainSpace, terrainChunk, WindSpace);
    // With the cells before it, only the part in the wind. In int64_t, since the cell before can be past the smallest int32_t
    const core::CellBox& all = WindLayout.GetCells();
    for (int32_t axis = 0; axis < core::CellCoord::AxisCount; ++axis)
    {
        windCells.Min[axis] = static_cast<int32_t>(std::max(int64_t{ windCells.Min[axis] } - 1, int64_t{ all.Min[axis] }));
        windCells.Max[axis] = std::min(windCells.Max[axis], all.Max[axis]);
    }
    NoteWindCells(windCells);
}

void WindObstacleUpdater::NoteWindCells(const core::CellBox& windCells)
{
    core::ForEachCellInBox(windCells, [this](const core::CellCoord& windCell) {
        std::uint8_t& isChanged = IsWindCellChanged[WindLayout.ToIndex(WindLayout.ToLocal(windCell))];
        if (isChanged == 0)
        {
            isChanged = 1;
            ChangedWindCells.push_back(windCell);
        }
    });
}

void WindObstacleUpdater::ClearNotedWindCells()
{
    for (const core::CellCoord& windCell : ChangedWindCells)
    {
        IsWindCellChanged[WindLayout.ToIndex(WindLayout.ToLocal(windCell))] = 0;
    }
    ChangedWindCells.clear();
}

wind::WindObstacle WindObstacleUpdater::CalculateObstacle(
    const core::CellCoord& windCell, const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials) const
{
    // Create checked that the terrain cells under the wind, and of one wind cell beyond it, fit in int32_t
    const core::CellBox terrainCells = core::GetCellsInCell(WindSpace, windCell, TerrainSpace);
    wind::WindObstacle obstacle{ static_cast<float>(terrainModule.GetSolidShare(terrainCells, materials)) };
    for (int32_t axis = 0; axis < core::CellCoord::AxisCount; ++axis)
    {
        const core::CellBox faceCells = GetFaceTerrainCells(terrainCells, axis);
        obstacle.NextOpenShares[static_cast<std::size_t>(axis)] = static_cast<float>(1.0 - terrainModule.GetBlockedShare(faceCells, axis, materials));
    }
    return obstacle;
}
} // namespace fudo::world::rules
