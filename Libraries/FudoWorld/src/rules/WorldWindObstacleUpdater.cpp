// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "WindObstacleUpdater.h"

#include <algorithm>
#include <cstddef>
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
} // namespace

core::Result<WindObstacleUpdater> WindObstacleUpdater::Create(
    const core::GridSpace& terrainSpace, const core::GridSpace& windSpace, const WindAreaDesc& area)
{
    if (windSpace.CellSize < terrainSpace.CellSize)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the cells of the wind must not be smaller than the cells of the terrain");
    }
    const core::CellBox areaCells = GetCellsOfChunks(windSpace, area.MinChunk, area.MaxChunk);
    if (!core::IsCellInCellRange(windSpace, areaCells.Min, terrainSpace) || !core::IsCellInCellRange(windSpace, areaCells.Max, terrainSpace))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the WindAreaDesc reaches outside the range of the terrain's cell coordinates");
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

    // Boxes with the same first cell are the same box: either the same wind cell, or the cells over the same terrain chunk.
    // Sorted, so they are calculated in an order that does not depend on the order of the changes
    const auto toKey = [](const core::CellBox& box) { return std::tuple{ box.Min.Z, box.Min.Y, box.Min.X }; };
    std::sort(ChangedWindCells.begin(), ChangedWindCells.end(), [&](const core::CellBox& a, const core::CellBox& b) { return toKey(a) < toKey(b); });
    const auto duplicates =
        std::unique(ChangedWindCells.begin(), ChangedWindCells.end(), [](const core::CellBox& a, const core::CellBox& b) { return a.Min == b.Min; });
    ChangedWindCells.erase(duplicates, ChangedWindCells.end());

    for (const core::CellBox& windCells : ChangedWindCells)
    {
        UpdateSolidShares(windCells, terrainModule, materials, wind);
    }
}

void WindObstacleUpdater::NoteWindCellsOver(const core::ChunkCoord& terrainChunk)
{
    const core::CellBox over = core::GetCellsOverChunk(TerrainSpace, terrainChunk, WindSpace);
    // Only the part in the area
    const core::CellBox windCells{
        core::CellCoord{
            std::max(over.Min.X, AreaCells.Min.X),
            std::max(over.Min.Y, AreaCells.Min.Y),
            std::max(over.Min.Z, AreaCells.Min.Z),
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

void WindObstacleUpdater::UpdateSolidShares(
    const core::CellBox& windCells, const terrain::Terrain& terrainModule, const core::MaterialRegistry& materials, sim::Wind& wind)
{
    SolidShares.clear();
    // int64_t, since the last cell can be the largest int32_t
    for (int64_t z = windCells.Min.Z; z <= windCells.Max.Z; ++z)
    {
        for (int64_t y = windCells.Min.Y; y <= windCells.Max.Y; ++y)
        {
            for (int64_t x = windCells.Min.X; x <= windCells.Max.X; ++x)
            {
                const core::CellCoord windCell{ static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(z) };
                // Create checked that the terrain cells of the area fit in int32_t
                const core::CellBox terrainCells = core::GetCellsInCell(WindSpace, windCell, TerrainSpace);
                SolidShares.push_back(static_cast<float>(terrainModule.GetSolidShare(terrainCells, materials)));
            }
        }
    }
    const core::ValidationResult set = wind.SetSolidShares(windCells, SolidShares);
    FUDO_ASSERT_MSG(set.IsSuccess(), "every cell of the area must be in a chunk of the wind, and the shares are from 0 to 1");
}
} // namespace fudo::world::rules
