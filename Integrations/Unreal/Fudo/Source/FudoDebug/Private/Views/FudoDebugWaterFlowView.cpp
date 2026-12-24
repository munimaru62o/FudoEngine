// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Views/FudoDebugWaterFlowView.h"

#include <vector>

#include "Components/LineBatchComponent.h"
#include "FudoConversion.h"
#include "Views/FudoDebugArrows.h"
#include "Views/FudoDebugWaterView.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/water/WaterLayer.h"
#include "fudo/sim/water/WaterVelocity.h"
#include "fudo/world/World.h"

AFudoDebugWaterFlowView::AFudoDebugWaterFlowView()
{
    Lines = CreateDefaultSubobject<ULineBatchComponent>(TEXT("Lines"));
    Lines->SetupAttachment(RootComponent);
}

void AFudoDebugWaterFlowView::Update(const UFudoWorldSubsystem& subsystem)
{
    const fudo::world::World* world = subsystem.GetFudoWorld();
    if (world == nullptr || world->GetWater() == nullptr)
    {
        return;
    }
    const fudo::sim::Water& water = *world->GetWater();
    const fudo::core::ColumnSpace space = water.GetSpace();
    FFudoDebugArrows arrows(FudoConversion::FromFudoLength(space.CellSize), ReferenceSpeed);

    // Added in double: on high ground, a small depth added in float would be rounded away
    const auto getLocation = [&](const fudo::core::ColumnCoord& column, float floor, float height) {
        const fudo::core::WorldPos level{
            (column.X + 0.5) * space.CellSize,
            (column.Y + 0.5) * space.CellSize,
            static_cast<double>(floor) + static_cast<double>(height),
        };
        return FudoConversion::FromFudo(level) + FVector(0.0, 0.0, HeightAboveLevel);
    };

    std::vector<fudo::sim::WaterVelocity> velocities(static_cast<size_t>(fudo::core::GetCellsPerChunk(space)));
    for (int32 chunkIndex = 0; chunkIndex < water.GetChunkCount(); ++chunkIndex)
    {
        const fudo::core::ChunkView<float, fudo::core::ColumnSpace> depths = water.GetDepthView(chunkIndex);
        const fudo::core::ChunkView<float, fudo::core::ColumnSpace> groundHeights = water.GetGroundHeightView(chunkIndex);
        water.GetVelocities(chunkIndex, velocities);
        const fudo::core::ColumnCoord firstColumn = fudo::core::ChunkToCell(space, depths.GetCoord());
        for (int32 index = 0; index < depths.GetCellCount(); ++index)
        {
            const float depth = depths.GetAt(index);
            if (depth < AFudoDebugWaterView::MinVisibleDepth)
            {
                continue;
            }
            const fudo::core::ColumnCoord column = firstColumn + fudo::core::IndexToLocal(space, index);
            const FVector location = getLocation(column, groundHeights.GetAt(index), depth);
            arrows.Add(location, FudoConversion::FromFudoWaterVelocity(velocities[static_cast<size_t>(index)]));
        }
        water.ForEachLowerLayer(chunkIndex, [&](const fudo::core::ColumnCoord& column, const fudo::sim::WaterLayer& layer) {
            if (layer.Depth < AFudoDebugWaterView::MinVisibleDepth)
            {
                return;
            }
            const FVector location = getLocation(column, layer.Floor, fudo::sim::GetFilledHeight(layer));
            arrows.Add(location, FudoConversion::FromFudoWaterVelocity(layer.Velocity), SDPG_Foreground);
        });
    }
    arrows.Draw(*Lines);
}
