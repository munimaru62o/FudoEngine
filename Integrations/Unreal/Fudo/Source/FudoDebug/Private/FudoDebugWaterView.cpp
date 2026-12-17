// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoDebugWaterView.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Grid/FudoConversion.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/water/Water.h"
#include "fudo/world/World.h"

namespace
{
const FLinearColor WaterColor(0.05f, 0.3f, 0.9f);

/** Shallower water is not drawn (m). Water that flowed away leaves a film on the ground that gets thinner but never quite disappears. */
constexpr float MinVisibleDepth = 0.001f;
} // namespace

AFudoDebugWaterView::AFudoDebugWaterView()
{
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> material(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    CubeMaterial = material.Object;
}

void AFudoDebugWaterView::Update(const UFudoWorldSubsystem& subsystem)
{
    const fudo::world::World* world = subsystem.GetFudoWorld();
    if (world == nullptr || world->GetWater() == nullptr)
    {
        return;
    }
    const fudo::sim::Water& water = *world->GetWater();
    const fudo::core::ColumnSpace space = water.GetSpace();
    const double cubeSize = GetCubeSize();
    const double horizontalScale = FudoConversion::FromFudoLength(space.CellSize) / cubeSize;

    ChunkComponents.SetNum(water.GetChunkCount());
    TArray<FTransform> boxes;
    for (int32 chunkIndex = 0; chunkIndex < water.GetChunkCount(); ++chunkIndex)
    {
        const fudo::core::ChunkView<float, fudo::core::ColumnSpace> depths = water.GetDepthView(chunkIndex);
        const fudo::core::ChunkView<float, fudo::core::ColumnSpace> groundHeights = water.GetGroundHeightView(chunkIndex);
        const fudo::core::ColumnCoord firstColumn = fudo::core::ChunkToCell(space, depths.GetCoord());

        boxes.Reset();
        for (int32 index = 0; index < depths.GetCellCount(); ++index)
        {
            const double depth = depths.GetAt(index);
            if (depth < MinVisibleDepth)
            {
                continue;
            }
            const fudo::core::ColumnCoord column = firstColumn + fudo::core::IndexToLocal(space, index);
            const fudo::core::WorldPos center{
                (column.X + 0.5) * space.CellSize,
                (column.Y + 0.5) * space.CellSize,
                groundHeights.GetAt(index) + depth / 2.0,
            };
            const FVector scale(horizontalScale, horizontalScale, FudoConversion::FromFudoLength(depth) / cubeSize);
            boxes.Emplace(FQuat::Identity, FudoConversion::FromFudo(center), scale);
        }

        TObjectPtr<UInstancedStaticMeshComponent>& component = ChunkComponents[chunkIndex];
        if (component == nullptr)
        {
            // A chunk gets its component with its first water
            if (boxes.IsEmpty())
            {
                continue;
            }
            component = CreateCubes(GetMaterialInstance());
            component->SetCastShadow(false);
        }
        component->ClearInstances();
        component->AddInstances(boxes, false, true);
    }
}

UMaterialInstanceDynamic* AFudoDebugWaterView::GetMaterialInstance()
{
    if (MaterialInstance == nullptr)
    {
        MaterialInstance = UMaterialInstanceDynamic::Create(CubeMaterial, this);
        MaterialInstance->SetVectorParameterValue(ColorParameterName, WaterColor);
    }
    return MaterialInstance;
}
