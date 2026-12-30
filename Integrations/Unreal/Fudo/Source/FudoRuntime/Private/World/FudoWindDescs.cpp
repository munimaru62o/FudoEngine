// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWindDescs.h"

#include "Areas/FudoWindArea.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "Settings/FudoSettings.h"
#include "World/FudoLevelActors.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/GridSpace.h"

namespace
{
/**
 * The most cells the area of the wind may have (2^18, e.g. 64 x 64 x 64, or 256 m x 256 m x 256 m with cells of 4 m).
 * Lower than for the water, since each cell is calculated many times per step to keep the air even.
 */
constexpr int64 MaxWindCells = int64{ 1 } << 18;

/**
 * The chunks of the wind area placed in a level. Logs why and returns false if the area cannot be used.
 *
 * @param windSpace Must have passed fudo::core::Validate().
 */
bool ConvertWindArea(const AFudoWindArea& area, const fudo::core::GridSpace& windSpace, fudo::world::WindAreaDesc& out)
{
    const FBox box = area.GetBox();
    const fudo::core::Result<fudo::core::CellBox> cells =
        fudo::core::WorldBoxToCells(windSpace, FudoConversion::ToFudo(box.Min), FudoConversion::ToFudo(box.Max));
    if (cells.HasError())
    {
        LogFudoError(*area.GetName(), cells.GetError());
        return false;
    }
    if (fudo::core::IsEmpty(*cells))
    {
        UE_LOG(LogFudo, Error, TEXT("%s: the box is thinner than a wind cell on some axis, so it has no wind"), *area.GetName());
        return false;
    }

    const fudo::core::ChunkCoord minChunk = fudo::core::CellToChunk(windSpace, cells->Min);
    const fudo::core::ChunkCoord maxChunk = fudo::core::CellToChunk(windSpace, cells->Max);
    const int64 chunkCountX = int64{ maxChunk.X } - minChunk.X + 1;
    const int64 chunkCountY = int64{ maxChunk.Y } - minChunk.Y + 1;
    const int64 chunkCountZ = int64{ maxChunk.Z } - minChunk.Z + 1;
    const int64 maxChunkCount = MaxWindCells / fudo::core::GetCellsPerChunk(windSpace);
    // Divided instead of multiplied, so a huge area does not overflow
    if (maxChunkCount == 0 || chunkCountX > maxChunkCount / chunkCountY / chunkCountZ)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("%s: the area of %lld x %lld x %lld wind chunks has more than %lld cells, so the level has no wind"),
            *area.GetName(),
            chunkCountX,
            chunkCountY,
            chunkCountZ,
            MaxWindCells);
        return false;
    }
    out.MinChunk = minChunk;
    out.MaxChunk = maxChunk;
    return true;
}
} // namespace

TOptional<FWindDescs> MakeWindDescs(const UFudoSettings& settings, UWorld& level)
{
    const AFudoWindArea* area = FindOnlyActor<AFudoWindArea>(level);
    if (area == nullptr)
    {
        return {};
    }

    FWindDescs descs;
    descs.Wind.Space.CellSize = settings.WindCellSize;
    descs.Wind.Space.ChunkShift = settings.WindChunkShift;
    // A whole number of steps of the world, which the world requires. Rounded in double, so a huge value does not overflow
    const double windStepInterval = FMath::Max(1.0, FMath::RoundToDouble(settings.WindStepSeconds * settings.StepsPerSecond));
    if (!(windStepInterval <= fudo::world::MaxWindStepInterval))
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("WindStepSeconds (%g s) in Project Settings > Plugins > Fudo is longer than %d steps, so the level has no wind"),
            settings.WindStepSeconds,
            fudo::world::MaxWindStepInterval);
        return {};
    }
    descs.Wind.StepSeconds = windStepInterval / settings.StepsPerSecond;
    descs.Wind.PressureIterations = settings.WindPressureIterations;
    descs.Wind.AmbientWind = FudoConversion::ToFudoWindVelocity(area->GetAmbientWind());
    // World::Create checks this too, but the area can only be converted with a valid size of the cells
    if (const fudo::core::ValidationResult valid = fudo::wind::Validate(descs.Wind); valid.HasError())
    {
        LogFudoError(TEXT("The wind settings in Project Settings > Plugins > Fudo, or the ambient wind of the wind area, are not valid, so the level "
                          "has no wind"),
            valid.GetError());
        return {};
    }
    if (!ConvertWindArea(*area, descs.Wind.Space, descs.Area))
    {
        return {};
    }
    return descs;
}
