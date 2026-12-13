// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/terrain/Terrain.h"

#include <variant>

namespace fudo::terrain
{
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

    void Terrain::ApplyCommands()
    {
        Commands.ConsumeAll([this](const EditCommand& command)
        {
            std::visit([this](const auto& edit) { Apply(edit); }, command);
        });

        for (const core::ChunkCoord& chunk : ChangedChunks)
        {
            Changes.MarkChanged(chunk);
        }
        ChangedChunks.clear();
        ChangedChunkSet.clear();
    }

    void Terrain::Apply(const SetMaterialCommand& command)
    {
        const core::GridSpace& space = Cells.GetSpace();
        const core::ChunkCoord chunk = core::CellToChunk(space, command.Cell);
        core::MaterialId* cells = Cells.FindChunkData(chunk);
        if (cells == nullptr)
        {
            // A missing chunk is all EmptyMaterialId, so setting EmptyMaterialId changes nothing
            if (command.Material == core::EmptyMaterialId)
            {
                return;
            }
            cells = Cells.CreateChunk(chunk, core::EmptyMaterialId);
        }

        core::MaterialId& target = cells[core::LocalToIndex(space, core::CellToLocal(space, command.Cell))];
        if (target == command.Material)
        {
            return;
        }
        target = command.Material;
        NoteChanged(chunk);
    }

    void Terrain::NoteChanged(const core::ChunkCoord& chunk)
    {
        if (ChangedChunkSet.insert(chunk).second)
        {
            ChangedChunks.push_back(chunk);
        }
    }
}
