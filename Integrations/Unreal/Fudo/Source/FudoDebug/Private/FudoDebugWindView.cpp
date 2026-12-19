// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoDebugWindView.h"

#include <vector>

#include "Components/LineBatchComponent.h"
#include "FudoDebugArrows.h"
#include "Grid/FudoConversion.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindVelocity.h"
#include "fudo/world/World.h"

namespace
{
FVector FromFudoVelocity(const fudo::sim::WindVelocity& velocity)
{
    return FVector(
        FudoConversion::FromFudoLength(velocity.X), FudoConversion::FromFudoLength(velocity.Y), FudoConversion::FromFudoLength(velocity.Z));
}
} // namespace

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
    const fudo::sim::Wind& wind = *world->GetWind();
    const fudo::core::GridSpace space = wind.GetSpace();
    FFudoDebugArrows arrows(FudoConversion::FromFudoLength(space.CellSize), FromFudoVelocity(wind.GetAmbientWind()).Length());

    std::vector<fudo::sim::WindVelocity> velocities(static_cast<size_t>(fudo::core::GetCellsPerChunk(space)));
    for (int32 chunkIndex = 0; chunkIndex < wind.GetChunkCount(); ++chunkIndex)
    {
        wind.GetVelocities(chunkIndex, velocities);
        const fudo::core::CellCoord firstCell = fudo::core::ChunkToCell(space, wind.GetChunkCoord(chunkIndex));
        for (int32 index = 0; index < static_cast<int32>(velocities.size()); ++index)
        {
            const fudo::core::CellCoord cell = firstCell + fudo::core::IndexToLocal(space, index);
            if (const float* solidShare = wind.TryGetSolidShare(cell); solidShare != nullptr && *solidShare >= 1.0f)
            {
                continue;
            }
            const FVector center = FudoConversion::FromFudo(fudo::core::CellToWorldCenter(space, cell));
            arrows.Add(center, FromFudoVelocity(velocities[static_cast<size_t>(index)]));
        }
    }
    arrows.Draw(*Lines);
}
