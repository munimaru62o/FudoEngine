// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Capture/FudoLevelCapture.h"

#include "Areas/FudoCaptureArea.h"
#include "Capture/FudoCollisionCapture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FudoLog.h"
#include "Grid/FudoConversion.h"
#include "HAL/PlatformTime.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Terrain.h"

namespace
{
/**
 * The most cells a capture area may have (2^27, or 1 km x 1 km x 16 m with cells of 0.5 m).
 * Every cell that is filled takes memory, so a box scaled by mistake could otherwise use it up.
 */
constexpr int64 MaxCaptureCells = int64{ 1 } << 27;
} // namespace

namespace FudoLevelCapture
{
TArray<FFudoCaptureAreaDesc> FindAreas(const UWorld& level)
{
    TArray<FFudoCaptureAreaDesc> areas;
    for (TActorIterator<AFudoCaptureArea> it(&level); it; ++it)
    {
        const AFudoCaptureArea& area = **it;
        FFudoCaptureAreaDesc& desc = areas.AddDefaulted_GetRef();
        desc.Name = area.GetName();
        desc.Box = area.GetBox();
        desc.MaterialId = area.GetMaterialId();
    }
    return areas;
}

int32 Capture(const UWorld& level, TConstArrayView<FFudoCaptureAreaDesc> areas, fudo::world::World& world)
{
    const fudo::core::GridSpace space = world.GetTerrain()->GetSpace();
    int32 skippedCount = 0;
    for (const FFudoCaptureAreaDesc& area : areas)
    {
        // --- Material ---
        const TOptional<fudo::core::MaterialId> material = FudoConversion::ToFudoMaterialId(area.MaterialId);
        if (!material.IsSet() || *material == fudo::core::EmptyMaterialId || !world.GetMaterials().IsRegistered(*material))
        {
            UE_LOG(
                LogFudo, Error, TEXT("%s: the material ID %d is the empty material or is not in the materials table"), *area.Name, area.MaterialId);
            ++skippedCount;
            continue;
        }

        // --- Cells ---
        const fudo::core::Result<fudo::core::CellBox> cells =
            fudo::core::WorldBoxToCells(space, FudoConversion::ToFudo(area.Box.Min), FudoConversion::ToFudo(area.Box.Max));
        if (cells.HasError())
        {
            LogFudoError(*area.Name, cells.GetError());
            ++skippedCount;
            continue;
        }
        if (fudo::core::IsEmpty(*cells) || fudo::core::HasMoreCellsThan(*cells, MaxCaptureCells))
        {
            UE_LOG(LogFudo, Error, TEXT("%s: the box has no cell in it, or more than %lld cells"), *area.Name, MaxCaptureCells);
            ++skippedCount;
            continue;
        }

        // --- Capture ---
        const double startSeconds = FPlatformTime::Seconds();
        int64 editCount = 0;
        const auto fill = [&world, &material, &editCount](const fudo::core::CellBox& filledCells) {
            // Cannot fail, since the material is registered and the box is not empty
            verify(!world.Enqueue(fudo::terrain::FillBoxCommand{ filledCells, *material }).HasError());
            ++editCount;
        };
        const int32 componentCount = FudoCollisionCapture::ForEachCellBox(level, space, *cells, fill);
        UE_LOG(LogFudo,
            Log,
            TEXT("%s: captured %d components as %lld terrain edits in %.1f ms"),
            *area.Name,
            componentCount,
            editCount,
            (FPlatformTime::Seconds() - startSeconds) * 1000.0);
        UE_CLOG(componentCount == 0, LogFudo, Warning, TEXT("%s: there is nothing to capture in the box"), *area.Name);
    }
    return skippedCount;
}
} // namespace FudoLevelCapture
