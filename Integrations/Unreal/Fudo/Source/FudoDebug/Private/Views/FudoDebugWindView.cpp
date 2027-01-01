// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Views/FudoDebugWindView.h"

#include <vector>

#include "Components/LineBatchComponent.h"
#include "FudoConversion.h"
#include "Views/FudoDebugArrows.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/core/grid/CellBoxLayout.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/wind/Wind.h"
#include "fudo/wind/WindVelocity.h"
#include "fudo/world/World.h"

AFudoDebugWindView::AFudoDebugWindView()
{
    Lines = CreateDefaultSubobject<ULineBatchComponent>(TEXT("Lines"));
    Lines->SetupAttachment(RootComponent);
}

void AFudoDebugWindView::Update(const UFudoWorldSubsystem& subsystem)
{
    const fudo::world::World* world = subsystem.GetFudoWorld();
    if (world == nullptr || world->GetWind() == nullptr)
    {
        return;
    }
    const fudo::wind::Wind& wind = *world->GetWind();
    const fudo::core::GridSpace space = wind.GetSpace();
    FFudoDebugArrows arrows(FudoConversion::FromFudoLength(space.CellSize), FudoConversion::FromFudoWindVelocity(wind.GetAmbientWind()).Length());

    const fudo::core::CellBoxLayout layout = wind.GetLayout();
    std::vector<fudo::wind::WindVelocity> velocities(static_cast<size_t>(layout.GetCellCount()));
    wind.GetVelocities(velocities);
    size_t index = 0;
    fudo::core::ForEachCellInBox(layout.GetCells(), [&](const fudo::core::CellCoord& cell) {
        const FVector velocity = FudoConversion::FromFudoWindVelocity(velocities[index]);
        ++index;
        if (*wind.TryGetSolidShare(cell) < 1.0f)
        {
            arrows.Add(FudoConversion::FromFudo(fudo::core::CellToWorldCenter(space, cell)), velocity);
        }
    });
    arrows.Draw(*Lines);
}
