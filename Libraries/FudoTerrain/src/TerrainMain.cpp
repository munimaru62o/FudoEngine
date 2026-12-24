// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/terrain/Terrain.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <variant>
#include <vector>

#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/geometry/CellTraversal.h"
#include "fudo/core/space/BoxChunks.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/ColumnSpace.h"

namespace fudo::terrain
{
namespace
{
// A new kind of EditCommand needs an overload of CheckEdit, or Enqueue fails to compile

core::ValidationResult CheckEdit(const SetMaterialCommand&)
{
    return core::MakeSuccess();
}

core::ValidationResult CheckEdit(const FillBoxCommand& command)
{
    if (core::IsEmpty(command.Box))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the box of the edit has Min above Max on an axis");
    }
    return core::MakeSuccess();
}
} // namespace

core::ValidationResult Validate(const TerrainDesc& desc)
{
    if (const core::ValidationResult space = core::Validate(desc.Space); space.HasError())
    {
        return space;
    }
    if (desc.MaxTrackedChunks <= 0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "TerrainDesc::MaxTrackedChunks must be more than 0");
    }
    return core::MakeSuccess();
}

core::Result<Terrain> Terrain::Create(const TerrainDesc& desc)
{
    if (const core::ValidationResult valid = Validate(desc); valid.HasError())
    {
        return core::Unexpected{ valid.GetError() };
    }
    return Terrain(desc);
}

Terrain::Terrain(const TerrainDesc& desc)
    : Cells(desc.Space)
    , Changes(desc.MaxTrackedChunks)
{
}

core::ValidationResult Terrain::Enqueue(const EditCommand& command)
{
    if (const core::ValidationResult valid = std::visit([](const auto& edit) { return CheckEdit(edit); }, command); valid.HasError())
    {
        return valid;
    }
    Commands.Push(command);
    return core::MakeSuccess();
}

void Terrain::ApplyCommands()
{
    Commands.ConsumeAll([this](const EditCommand& command) { std::visit([this](const auto& edit) { Apply(edit); }, command); });

    for (const core::ChunkCoord& chunk : ChangedChunks)
    {
        Changes.MarkChanged(chunk);
    }
    ChangedChunks.clear();
    ChangedChunkSet.clear();
}

std::optional<TerrainGround> Terrain::FindGround(const core::ColumnCoord& column, const core::MaterialRegistry& materials) const
{
    const core::GridSpace& space = Cells.GetSpace();
    const core::ChunkCoord chunk = core::CellToChunk(space, core::CellCoord{ column.X, column.Y, 0 });
    const auto chunkZs = ChunkZsByColumn.find(core::ColumnChunkCoord{ chunk.X, chunk.Y });
    if (chunkZs == ChunkZsByColumn.end())
    {
        return std::nullopt;
    }

    const core::CellCoord local = core::CellToLocal(space, core::CellCoord{ column.X, column.Y, 0 });
    for (const int32_t chunkZ : chunkZs->second)
    {
        const core::ChunkCoord coord{ chunk.X, chunk.Y, chunkZ };
        const std::span<const TerrainCell> cells = Cells.FindChunkData(coord);
        for (int32_t z = core::GetChunkSizeInCells(space) - 1; z >= 0; --z)
        {
            const TerrainCell& cell = cells[static_cast<std::size_t>(core::LocalToIndex(space, core::CellCoord{ local.X, local.Y, z }))];
            if (materials.Get(cell.Material).IsSolid)
            {
                // In double, since the top of the highest cell does not fit in int32_t
                const double height = (static_cast<double>(core::ChunkToCell(space, coord).Z) + z + GetFillRatio(cell.Fill)) * space.CellSize;
                return TerrainGround{ height, cell.Material };
            }
        }
    }
    return std::nullopt;
}

void Terrain::ForEachGap(const core::ColumnBox& columns, const core::MaterialRegistry& materials, core::FunctionRef<void(const TerrainGap&)> fn) const
{
    FUDO_ASSERT_MSG(!core::IsEmpty(columns), "the box must have columns");
    if (core::IsEmpty(columns))
    {
        return;
    }
    const core::GridSpace& space = Cells.GetSpace();
    std::vector<uint8_t> fills(static_cast<std::size_t>(core::GetChunkSizeInCells(space)));

    // Above the highest chunk, everything is open
    double ceiling = std::numeric_limits<double>::infinity();
    bool hasOpenCell = true;
    // One above every chunk. In int64_t, since the highest chunk can be the largest int32_t
    int64_t chunkAbove = int64_t{ std::numeric_limits<int32_t>::max() } + 1;
    // From the highest chunk down, skipping the ones that do not exist
    while (const std::optional<int32_t> chunkZ = FindChunkZBelow(columns, chunkAbove))
    {
        // All cells of a chunk that does not exist are open
        const bool hasMissingChunkBetween = chunkAbove - *chunkZ > 1;
        hasOpenCell = hasOpenCell || hasMissingChunkBetween;

        GetHighestSolidFills(columns, *chunkZ, materials, fills);
        const double firstZ = core::ChunkToCell(space, core::ChunkCoord{ 0, 0, *chunkZ }).Z;
        for (int32_t z = core::GetChunkSizeInCells(space) - 1; z >= 0; --z)
        {
            const uint8_t fill = fills[static_cast<std::size_t>(z)];
            if (fill == 0)
            {
                hasOpenCell = true;
                continue;
            }
            if (hasOpenCell)
            {
                const TerrainGap gap{ (firstZ + z + GetFillRatio(fill)) * space.CellSize, ceiling };
                fn(gap);
            }
            ceiling = (firstZ + z) * space.CellSize;
            hasOpenCell = false;
        }
        chunkAbove = *chunkZ;
    }
}

double Terrain::GetSolidShare(const core::CellBox& cells, const core::MaterialRegistry& materials) const
{
    FUDO_ASSERT_MSG(!core::IsEmpty(cells), "the box must have cells");
    if (core::IsEmpty(cells))
    {
        return 0.0;
    }
    const core::GridSpace& space = Cells.GetSpace();
    // The fills are summed as integers, so a box that solid cells fill to the top gives exactly 1
    uint64_t solidFillSum = 0;
    core::ForEachChunkInBox(space, cells, [&](const core::ChunkCoord& chunk, const core::CellBox& local) {
        const std::span<const TerrainCell> chunkCells = Cells.FindChunkData(chunk);
        if (chunkCells.empty())
        {
            return;
        }
        for (int32_t z = local.Min.Z; z <= local.Max.Z; ++z)
        {
            for (int32_t y = local.Min.Y; y <= local.Max.Y; ++y)
            {
                // X is the fastest axis of the chunk's array, so the cells of a row are next to each other
                std::size_t index = static_cast<std::size_t>(core::LocalToIndex(space, core::CellCoord{ local.Min.X, y, z }));
                for (int32_t x = local.Min.X; x <= local.Max.X; ++x, ++index)
                {
                    const TerrainCell& cell = chunkCells[index];
                    if (materials.Get(cell.Material).IsSolid)
                    {
                        solidFillSum += cell.Fill;
                    }
                }
            }
        }
    });
    // In double, since the number of cells can be beyond int64_t for a huge box
    double cellCount = 1.0;
    for (int32_t axis = 0; axis < core::CellCoord::AxisCount; ++axis)
    {
        cellCount *= static_cast<double>(int64_t{ cells.Max[axis] } - cells.Min[axis] + 1);
    }
    return static_cast<double>(solidFillSum) / (cellCount * FullFill);
}

double Terrain::GetBlockedShare(const core::CellBox& cells, int32_t axis, const core::MaterialRegistry& materials) const
{
    const bool isValid = !core::IsEmpty(cells) && axis >= 0 && axis < core::CellCoord::AxisCount;
    FUDO_ASSERT_MSG(isValid, "the box must have cells, and the axis must be X, Y or Z");
    if (!isValid)
    {
        return 0.0;
    }
    const core::GridSpace& space = Cells.GetSpace();
    // The two axes across the lines, and the number of lines along each.
    // In int64_t, since a box can reach across the whole range of cell coordinates
    const auto [acrossAxisA, acrossAxisB] = core::CellCoord::GetOtherAxes(axis);
    const int64_t lineCountA = int64_t{ cells.Max[acrossAxisA] } - cells.Min[acrossAxisA] + 1;
    const int64_t lineCountB = int64_t{ cells.Max[acrossAxisB] } - cells.Min[acrossAxisB] + 1;
    // How far each line is blocked, as a fill (0 to FullFill), the largest of the cells on it.
    // The cells of a line can be in several chunks, so they are gathered for every line before they are summed
    std::vector<uint8_t> lineFills(static_cast<std::size_t>(lineCountA * lineCountB), uint8_t{ 0 });
    core::ForEachChunkInBox(space, cells, [&](const core::ChunkCoord& chunk, const core::CellBox& local) {
        const std::span<const TerrainCell> chunkCells = Cells.FindChunkData(chunk);
        if (chunkCells.empty())
        {
            return;
        }
        const core::CellCoord origin = core::ChunkToCell(space, chunk);
        for (int32_t z = local.Min.Z; z <= local.Max.Z; ++z)
        {
            for (int32_t y = local.Min.Y; y <= local.Max.Y; ++y)
            {
                // X is the fastest axis of the chunk's array, so the cells of a row are next to each other
                std::size_t index = static_cast<std::size_t>(core::LocalToIndex(space, core::CellCoord{ local.Min.X, y, z }));
                for (int32_t x = local.Min.X; x <= local.Max.X; ++x, ++index)
                {
                    const TerrainCell& cell = chunkCells[index];
                    if (cell.Fill == 0 || !materials.Get(cell.Material).IsSolid)
                    {
                        continue;
                    }
                    const core::CellCoord coord = origin + core::CellCoord{ x, y, z };
                    const int64_t lineA = int64_t{ coord[acrossAxisA] } - cells.Min[acrossAxisA];
                    const int64_t lineB = int64_t{ coord[acrossAxisB] } - cells.Min[acrossAxisB];
                    uint8_t& lineFill = lineFills[static_cast<std::size_t>(lineB * lineCountA + lineA)];
                    // The fill starts at the bottom, so it blocks a line along Z completely
                    const uint8_t blockedFill = axis == core::AxisZ ? FullFill : cell.Fill;
                    lineFill = std::max(lineFill, blockedFill);
                }
            }
        }
    });
    // The fills are summed as integers, so a box with every line blocked completely gives exactly 1
    uint64_t blockedFillSum = 0;
    for (const uint8_t lineFill : lineFills)
    {
        blockedFillSum += lineFill;
    }
    return static_cast<double>(blockedFillSum) / (static_cast<double>(lineFills.size()) * FullFill);
}

std::optional<TerrainHit> Terrain::Trace(const core::WorldPos& from, const core::WorldPos& to) const
{
    std::optional<TerrainHit> hit;
    std::optional<core::CellCoord> cellBefore;
    const core::ValidationResult traversed = core::ForEachCellOnSegment(Cells.GetSpace(), from, to, [&](const core::CellCoord& cell) {
        if (GetMaterial(cell) != core::EmptyMaterialId)
        {
            hit = TerrainHit{ cell, cellBefore.value_or(cell) };
            return false;
        }
        cellBefore = cell;
        return true;
    });
    return traversed.HasError() ? std::nullopt : hit;
}

std::optional<int32_t> Terrain::FindChunkZBelow(const core::ColumnBox& columns, int64_t chunkZ) const
{
    const core::GridSpace& space = Cells.GetSpace();
    const core::ChunkCoord firstChunk = core::CellToChunk(space, core::CellCoord{ columns.Min.X, columns.Min.Y, 0 });
    const core::ChunkCoord lastChunk = core::CellToChunk(space, core::CellCoord{ columns.Max.X, columns.Max.Y, 0 });
    std::optional<int32_t> highest;
    // int64_t, since the last chunk can be the largest int32_t
    for (int64_t y = firstChunk.Y; y <= lastChunk.Y; ++y)
    {
        for (int64_t x = firstChunk.X; x <= lastChunk.X; ++x)
        {
            const auto chunkZs = ChunkZsByColumn.find(core::ColumnChunkCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) });
            if (chunkZs == ChunkZsByColumn.end())
            {
                continue;
            }
            // They go from the highest to the lowest, so the first one below chunkZ is the highest
            const auto below = std::upper_bound(chunkZs->second.begin(), chunkZs->second.end(), chunkZ, std::greater<>{});
            if (below != chunkZs->second.end())
            {
                highest = std::max(highest.value_or(*below), *below);
            }
        }
    }
    return highest;
}

void Terrain::GetHighestSolidFills(
    const core::ColumnBox& columns, int32_t chunkZ, const core::MaterialRegistry& materials, std::span<uint8_t> fills) const
{
    const core::GridSpace& space = Cells.GetSpace();
    std::ranges::fill(fills, uint8_t{ 0 });
    const int32_t firstZ = core::ChunkToCell(space, core::ChunkCoord{ 0, 0, chunkZ }).Z;
    // Subtracted before it is added to firstZ, since the end of the highest chunk is the largest int32_t
    const int32_t lastLocal = core::GetChunkSizeInCells(space) - 1;
    const core::CellBox box{
        core::CellCoord{ columns.Min.X, columns.Min.Y, firstZ },
        core::CellCoord{ columns.Max.X, columns.Max.Y, firstZ + lastLocal },
    };
    core::ForEachChunkInBox(space, box, [&](const core::ChunkCoord& chunk, const core::CellBox& local) {
        const std::span<const TerrainCell> cells = Cells.FindChunkData(chunk);
        if (cells.empty())
        {
            return;
        }
        core::ForEachCellInBox(local, [&](const core::CellCoord& cell) {
            const TerrainCell& terrainCell = cells[static_cast<std::size_t>(core::LocalToIndex(space, cell))];
            if (materials.Get(terrainCell.Material).IsSolid)
            {
                uint8_t& fill = fills[static_cast<std::size_t>(cell.Z)];
                fill = std::max(fill, terrainCell.Fill);
            }
        });
    });
}

std::span<TerrainCell> Terrain::CreateChunk(const core::ChunkCoord& chunk)
{
    std::vector<int32_t>& chunkZs = ChunkZsByColumn[core::ColumnChunkCoord{ chunk.X, chunk.Y }];
    chunkZs.insert(std::lower_bound(chunkZs.begin(), chunkZs.end(), chunk.Z, std::greater<>{}), chunk.Z);
    return Cells.CreateChunk(chunk, TerrainCell{});
}

void Terrain::Apply(const SetMaterialCommand& command)
{
    const TerrainCell value = MakeTerrainCell(command.Material, command.Fill);
    const core::GridSpace& space = Cells.GetSpace();
    const core::ChunkCoord chunk = core::CellToChunk(space, command.Cell);
    std::span<TerrainCell> cells = Cells.FindChunkData(chunk);
    if (cells.empty())
    {
        // A missing chunk is all empty, so emptying a cell changes nothing
        if (value == TerrainCell{})
        {
            return;
        }
        cells = CreateChunk(chunk);
    }

    TerrainCell& target = cells[static_cast<std::size_t>(core::LocalToIndex(space, core::CellToLocal(space, command.Cell)))];
    if (target == value)
    {
        return;
    }
    target = value;
    NoteChanged(chunk);
}

void Terrain::Apply(const FillBoxCommand& command)
{
    FUDO_ASSERT_MSG(!core::IsEmpty(command.Box), "Enqueue rejects empty boxes");
    const TerrainCell value = MakeTerrainCell(command.Material, command.Fill);
    core::ForEachChunkInBox(
        Cells.GetSpace(), command.Box, [&](const core::ChunkCoord& chunk, const core::CellBox& local) { FillChunk(chunk, local, value); });
}

void Terrain::FillChunk(const core::ChunkCoord& chunk, const core::CellBox& local, const TerrainCell& value)
{
    FUDO_ASSERT_MSG(IsValid(value), "the cells of the terrain must stay valid");
    std::span<TerrainCell> cells = Cells.FindChunkData(chunk);
    if (cells.empty())
    {
        // A missing chunk is all empty, so digging it changes nothing
        if (value == TerrainCell{})
        {
            return;
        }
        cells = CreateChunk(chunk);
    }

    const core::GridSpace& space = Cells.GetSpace();
    bool hasChanged = false;
    for (int32_t z = local.Min.Z; z <= local.Max.Z; ++z)
    {
        for (int32_t y = local.Min.Y; y <= local.Max.Y; ++y)
        {
            // X is the fastest axis of the chunk's array, so the cells of a row are next to each other
            std::size_t index = static_cast<std::size_t>(core::LocalToIndex(space, core::CellCoord{ local.Min.X, y, z }));
            for (int32_t x = local.Min.X; x <= local.Max.X; ++x, ++index)
            {
                if (cells[index] != value)
                {
                    cells[index] = value;
                    hasChanged = true;
                }
            }
        }
    }
    if (hasChanged)
    {
        NoteChanged(chunk);
    }
}

void Terrain::NoteChanged(const core::ChunkCoord& chunk)
{
    if (ChangedChunkSet.insert(chunk).second)
    {
        ChangedChunks.push_back(chunk);
    }
}
} // namespace fudo::terrain
