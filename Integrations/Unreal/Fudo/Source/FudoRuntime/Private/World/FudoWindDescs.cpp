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
#include "fudo/world/World.h"

namespace
{
/**
 * The most cells the area of the wind may have (2^18, e.g. 64 x 64 x 64, or 256 m x 256 m x 256 m with cells of 4 m).
 * Lower than for the water, since each cell is calculated many times per step to keep the air even.
 */
constexpr int64 MaxWindCells = int64{ 1 } << 18;

/**
 * The wind cells of the area placed in a level. Logs why and returns nothing if the area cannot be used.
 *
 * @param windSpace Must have passed fudo::core::Validate().
 */
TOptional<fudo::core::CellBox> ConvertWindArea(const AFudoWindArea& area, const fudo::core::GridSpace& windSpace)
{
    const FBox box = area.GetBox();
    const fudo::core::Result<fudo::core::CellBox> cells =
        fudo::core::WorldBoxToCells(windSpace, FudoConversion::ToFudo(box.Min), FudoConversion::ToFudo(box.Max));
    if (cells.HasError())
    {
        LogFudoError(*area.GetName(), cells.GetError());
        return {};
    }
    if (fudo::core::IsEmpty(*cells))
    {
        UE_LOG(LogFudo, Error, TEXT("%s: the box is thinner than a wind cell on some axis, so it has no wind"), *area.GetName());
        return {};
    }
    if (fudo::core::HasMoreCellsThan(*cells, MaxWindCells))
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("%s: the area of %lld x %lld x %lld wind cells has more than %lld cells, so the level has no wind"),
            *area.GetName(),
            int64{ cells->Max.X } - cells->Min.X + 1,
            int64{ cells->Max.Y } - cells->Min.Y + 1,
            int64{ cells->Max.Z } - cells->Min.Z + 1,
            MaxWindCells);
        return {};
    }
    return *cells;
}
} // namespace

TOptional<fudo::wind::WindDesc> MakeWindDesc(const UFudoSettings& settings, UWorld& level)
{
    const AFudoWindArea* area = FindOnlyActor<AFudoWindArea>(level);
    if (area == nullptr)
    {
        return {};
    }

    fudo::wind::WindDesc desc;
    desc.CellSize = settings.WindCellSize;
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
    desc.StepSeconds = windStepInterval / settings.StepsPerSecond;
    desc.PressureIterations = settings.WindPressureIterations;
    desc.AmbientWind = FudoConversion::ToFudoWindVelocity(area->GetAmbientWind());

    // The area can only be converted with a valid size of the cells
    const fudo::core::GridSpace space = fudo::wind::GetWindSpace(desc.CellSize);
    if (const fudo::core::ValidationResult valid = fudo::core::Validate(space); valid.HasError())
    {
        LogFudoError(TEXT("WindCellSize in Project Settings > Plugins > Fudo is not valid, so the level has no wind"), valid.GetError());
        return {};
    }
    const TOptional<fudo::core::CellBox> cells = ConvertWindArea(*area, space);
    if (!cells.IsSet())
    {
        return {};
    }
    desc.Cells = *cells;

    // World::Create checks this too, but fails as a whole: without the wind, the terrain and the water still work
    if (const fudo::core::ValidationResult valid = fudo::wind::Validate(desc); valid.HasError())
    {
        LogFudoError(TEXT("The wind settings in Project Settings > Plugins > Fudo, or the ambient wind of the wind area, are not valid, so the level "
                          "has no wind"),
            valid.GetError());
        return {};
    }
    return desc;
}
