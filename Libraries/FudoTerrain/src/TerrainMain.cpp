// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/terrain/Terrain.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <variant>

#include "fudo/core/geometry/CellTraversal.h"
#include "fudo/core/space/CellBox.h"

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

/**
 * @struct LocalRange
 * @brief The cells of one axis of a chunk that are inside a box, in the chunk's local coordinates (both ends included).
 */
struct LocalRange
{
    int32_t First;
    int32_t Last;
};

/** The part of [boxMin, boxMax] in a chunk that starts at chunkOrigin and ends at the local coordinate lastLocal. */
LocalRange ClipToChunk(int32_t boxMin, int32_t boxMax, int32_t chunkOrigin, int32_t lastLocal)
{
    // In int64_t, since a box can reach far from the chunk and the difference may not fit in int32_t
    const int64_t first = std::max<int64_t>(int64_t{ boxMin } - chunkOrigin, 0);
    const int64_t last = std::min<int64_t>(int64_t{ boxMax } - chunkOrigin, lastLocal);
    return LocalRange{ static_cast<int32_t>(first), static_cast<int32_t>(last) };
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

std::optional<double> Terrain::FindGroundHeight(const core::ColumnCoord& column, const core::MaterialRegistry& materials) const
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
                return (static_cast<double>(core::ChunkToCell(space, coord).Z) + z + GetFillRatio(cell.Fill)) * space.CellSize;
            }
        }
    }
    return std::nullopt;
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
    const core::GridSpace& space = Cells.GetSpace();
    const core::ChunkCoord firstChunk = core::CellToChunk(space, command.Box.Min);
    const core::ChunkCoord lastChunk = core::CellToChunk(space, command.Box.Max);
    // The counters are int64_t, so a box that ends at the largest chunk coordinate does not overflow them
    for (int64_t z = firstChunk.Z; z <= lastChunk.Z; ++z)
    {
        for (int64_t y = firstChunk.Y; y <= lastChunk.Y; ++y)
        {
            for (int64_t x = firstChunk.X; x <= lastChunk.X; ++x)
            {
                const core::ChunkCoord chunk{
                    static_cast<int32_t>(x),
                    static_cast<int32_t>(y),
                    static_cast<int32_t>(z),
                };
                FillChunk(chunk, command.Box, value);
            }
        }
    }
}

void Terrain::FillChunk(const core::ChunkCoord& chunk, const core::CellBox& box, const TerrainCell& value)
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
    const core::CellCoord origin = core::ChunkToCell(space, chunk);
    const int32_t lastLocal = core::GetChunkSizeInCells(space) - 1;
    const LocalRange xs = ClipToChunk(box.Min.X, box.Max.X, origin.X, lastLocal);
    const LocalRange ys = ClipToChunk(box.Min.Y, box.Max.Y, origin.Y, lastLocal);
    const LocalRange zs = ClipToChunk(box.Min.Z, box.Max.Z, origin.Z, lastLocal);

    bool hasChanged = false;
    for (int32_t z = zs.First; z <= zs.Last; ++z)
    {
        for (int32_t y = ys.First; y <= ys.Last; ++y)
        {
            // X is the fastest axis of the chunk's array, so the cells of a row are next to each other
            std::size_t index = static_cast<std::size_t>(core::LocalToIndex(space, core::CellCoord{ xs.First, y, z }));
            for (int32_t x = xs.First; x <= xs.Last; ++x, ++index)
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
