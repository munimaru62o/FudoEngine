// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "WindObstacleUpdater.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <tuple>

#include "fudo/core/base/Assert.h"
#include "fudo/core/grid/ChangeTracker.h"
#include "fudo/core/space/BoxChunks.h"
#include "fudo/core/space/GridOverlap.h"

namespace fudo::world::rules
{
namespace
{
/** The wind cells of a box of wind chunks. */
core::CellBox GetCellsOfChunks(const core::GridSpace& space, const core::ChunkCoord& minChunk, const core::ChunkCoord& maxChunk)
{
    const int32_t lastLocal = core::GetChunkSizeInCells(space) - 1;
    return core::CellBox{
        core::ChunkToCell(space, minChunk),
        core::ChunkToCell(space, maxChunk) + core::CellCoord{ lastLocal, lastLocal, lastLocal },
    };
}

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
    const core::GridSpace& terrainSpace, const core::GridSpace& windSpace, const WindAreaDesc& area)
{
    if (windSpace.CellSize < terrainSpace.CellSize)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the cells of the wind must not be smaller than the cells of the terrain");
    }
    const core::CellBox areaCells = GetCellsOfChunks(windSpace, area.MinChunk, area.MaxChunk);
    // The faces toward + of the last cells of the area are seen through half of the wind cells beyond it
    constexpr int32_t LastCell = std::numeric_limits<int32_t>::max();
    const bool hasCellsBeyond = areaCells.Max.X < LastCell && areaCells.Max.Y < LastCell && areaCells.Max.Z < LastCell;
    if (!core::IsCellInCellRange(windSpace, areaCells.Min, terrainSpace)
        || !hasCellsBeyond
        || !core::IsCellInCellRange(windSpace, areaCells.Max + core::CellCoord{ 1, 1, 1 }, terrainSpace))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument,
            "the WindAreaDesc, with one wind cell beyond it toward +, reaches outside the range of the terrain's cell coordinates");
    }
    return WindObstacleUpdater(terrainSpace, windSpace, area);
}

WindObstacleUpdater::WindObstacleUpdater(const core::GridSpace& terrainSpace, const core::GridSpace& windSpace, const WindAreaDesc& area)
    : TerrainSpace(terrainSpace)
    , WindSpace(windSpace)
    , AreaCells(GetCellsOfChunks(windSpace, area.MinChunk, area.MaxChunk))
{
}

void WindObstacleUpdater::Update(const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, sim::Wind& wind)
{
    ChangedWindCells.clear();
    const core::ChangeReadResult result =
        terrainModule.ForEachChangedChunk(LastSeenRevision, [this](const terrain::TerrainChunkChange& change) { NoteWindCellsOver(change.Coord); });
    if (result.NeedsFullRebuild)
    {
        ChangedWindCells.clear();
        NoteAllWindCells();
    }
    LastSeenRevision = result.Revision;

    // Sorted, so they are calculated in an order that does not depend on the order of the changes, and the same boxes are next to each other
    const auto toKey = [](const core::CellBox& box) { return std::tuple{ box.Min.Z, box.Min.Y, box.Min.X, box.Max.Z, box.Max.Y, box.Max.X }; };
    std::sort(ChangedWindCells.begin(), ChangedWindCells.end(), [&](const core::CellBox& a, const core::CellBox& b) { return toKey(a) < toKey(b); });
    const auto duplicates = std::unique(ChangedWindCells.begin(), ChangedWindCells.end(), [](const core::CellBox& a, const core::CellBox& b) {
        return a.Min == b.Min && a.Max == b.Max;
    });
    ChangedWindCells.erase(duplicates, ChangedWindCells.end());

    for (const core::CellBox& windCells : ChangedWindCells)
    {
        UpdateObstacles(windCells, terrainModule, materials, wind);
    }
}

void WindObstacleUpdater::NoteWindCellsOver(const core::ChunkCoord& terrainChunk)
{
    const core::CellBox over = core::GetCellsOverChunk(TerrainSpace, terrainChunk, WindSpace);
    // With the cells before it, only the part in the area. In int64_t, since the cell before can be past the smallest int32_t
    const auto getFirstCell = [&](int32_t axis) {
        return static_cast<int32_t>(std::max(int64_t{ over.Min[axis] } - 1, int64_t{ AreaCells.Min[axis] }));
    };
    const core::CellBox windCells{
        core::CellCoord{
            getFirstCell(0),
            getFirstCell(1),
            getFirstCell(2),
        },
        core::CellCoord{
            std::min(over.Max.X, AreaCells.Max.X),
            std::min(over.Max.Y, AreaCells.Max.Y),
            std::min(over.Max.Z, AreaCells.Max.Z),
        },
    };
    if (!core::IsEmpty(windCells))
    {
        ChangedWindCells.push_back(windCells);
    }
}

void WindObstacleUpdater::NoteAllWindCells()
{
    // The area is whole chunks, so each part is a whole chunk
    core::ForEachChunkInBox(WindSpace, AreaCells, [this](const core::ChunkCoord& chunk, const core::CellBox& local) {
        const core::CellCoord origin = core::ChunkToCell(WindSpace, chunk);
        ChangedWindCells.push_back(core::CellBox{ origin + local.Min, origin + local.Max });
    });
}

void WindObstacleUpdater::UpdateObstacles(
    const core::CellBox& windCells, const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, sim::Wind& wind)
{
    Obstacles.clear();
    // int64_t, since the last cell can be the largest int32_t
    for (int64_t z = windCells.Min.Z; z <= windCells.Max.Z; ++z)
    {
        for (int64_t y = windCells.Min.Y; y <= windCells.Max.Y; ++y)
        {
            for (int64_t x = windCells.Min.X; x <= windCells.Max.X; ++x)
            {
                const core::CellCoord windCell{ static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(z) };
                // Create checked that the terrain cells of the area, and of one wind cell beyond it, fit in int32_t
                const core::CellBox terrainCells = core::GetCellsInCell(WindSpace, windCell, TerrainSpace);
                sim::WindObstacle obstacle{ static_cast<float>(terrainModule.GetSolidShare(terrainCells, materials)) };
                for (int32_t axis = 0; axis < core::CellCoord::AxisCount; ++axis)
                {
                    const core::CellBox faceCells = GetFaceTerrainCells(terrainCells, axis);
                    obstacle.NextOpenShares[axis] = static_cast<float>(1.0 - terrainModule.GetBlockedShare(faceCells, axis, materials));
                }
                Obstacles.push_back(obstacle);
            }
        }
    }
    const core::ValidationResult set = wind.SetObstacles(windCells, Obstacles);
    FUDO_ASSERT_MSG(set.IsSuccess(), "every cell of the area must be in a chunk of the wind, and the shares are from 0 to 1");
}
} // namespace fudo::world::rules
