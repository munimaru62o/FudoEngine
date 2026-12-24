// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Views/FudoDebugWaterView.h"

#include <array>

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/LineBatchComponent.h"
#include "FudoConversion.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/water/Water.h"
#include "fudo/sim/water/WaterLayer.h"
#include "fudo/world/World.h"

namespace
{
/**
 * @struct FDepthBand
 * @brief The color of the water shallower than MaxDepth (m), and deeper than the band before it.
 */
struct FDepthBand
{
    float MaxDepth;
    FLinearColor Color;
};

/** In order of depth. The last one takes any deeper water. */
const std::array<FDepthBand, 5> DepthBands{
    FDepthBand{ fudo::sim::FullyWetDepth, FLinearColor(1.0f, 0.35f, 0.05f) },
    FDepthBand{ 0.05f, FLinearColor(0.45f, 0.8f, 1.0f) },
    FDepthBand{ 0.2f, FLinearColor(0.15f, 0.5f, 1.0f) },
    FDepthBand{ 1.0f, FLinearColor(0.05f, 0.25f, 0.85f) },
    FDepthBand{ TNumericLimits<float>::Max(), FLinearColor(0.02f, 0.08f, 0.4f) },
};

/** The size of the outline of a column, as a share of the column. The gap keeps the colors of columns next to each other apart. */
constexpr double OutlineShare = 0.9;

/** Adds the four edges of a horizontal square to lines, drawn over everything. center and halfSize are in cm. */
void AddOutline(TArray<FBatchedLine>& lines, const FVector& center, double halfSize, const FLinearColor& color)
{
    const std::array<FVector, 4> corners{
        center + FVector(-halfSize, -halfSize, 0.0),
        center + FVector(halfSize, -halfSize, 0.0),
        center + FVector(halfSize, halfSize, 0.0),
        center + FVector(-halfSize, halfSize, 0.0),
    };
    for (size_t i = 0; i < corners.size(); ++i)
    {
        lines.Emplace(corners[i], corners[(i + 1) % corners.size()], color, 0.0f, 0.0f, SDPG_Foreground);
    }
}

/** The index in DepthBands of the band that a depth is in. */
int32 FindDepthBand(float depth)
{
    for (int32 band = 0; band < static_cast<int32>(DepthBands.size()) - 1; ++band)
    {
        if (depth < DepthBands[band].MaxDepth)
        {
            return band;
        }
    }
    return static_cast<int32>(DepthBands.size()) - 1;
}
} // namespace

AFudoDebugWaterView::AFudoDebugWaterView()
{
    Cubes.Load();
    Outlines = CreateDefaultSubobject<ULineBatchComponent>(TEXT("Outlines"));
    Outlines->SetupAttachment(RootComponent);
    MaterialInstances.SetNum(static_cast<int32>(DepthBands.size()));
    BandComponents.SetNum(static_cast<int32>(DepthBands.size()));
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
    const double cubeSize = Cubes.GetSize();
    const double columnSize = FudoConversion::FromFudoLength(space.CellSize);
    const double horizontalScale = columnSize / cubeSize;

    std::array<TArray<FTransform>, DepthBands.size()> boxesByBand;
    const auto addBox = [&](const fudo::core::ColumnCoord& column, float floor, float height, int32 band) {
        const fudo::core::WorldPos center{
            (column.X + 0.5) * space.CellSize,
            (column.Y + 0.5) * space.CellSize,
            floor + height / 2.0,
        };
        const FVector scale(horizontalScale, horizontalScale, FudoConversion::FromFudoLength(height) / cubeSize);
        boxesByBand[static_cast<size_t>(band)].Emplace(FQuat::Identity, FudoConversion::FromFudo(center), scale);
    };

    TArray<FBatchedLine> outlines;
    for (int32 chunkIndex = 0; chunkIndex < water.GetChunkCount(); ++chunkIndex)
    {
        const fudo::core::ChunkView<float, fudo::core::ColumnSpace> depths = water.GetDepthView(chunkIndex);
        const fudo::core::ChunkView<float, fudo::core::ColumnSpace> groundHeights = water.GetGroundHeightView(chunkIndex);
        const fudo::core::ColumnCoord firstColumn = fudo::core::ChunkToCell(space, depths.GetCoord());
        for (int32 index = 0; index < depths.GetCellCount(); ++index)
        {
            const float depth = depths.GetAt(index);
            if (depth < MinVisibleDepth)
            {
                continue;
            }
            addBox(firstColumn + fudo::core::IndexToLocal(space, index), groundHeights.GetAt(index), depth, FindDepthBand(depth));
        }
        water.ForEachLowerLayer(chunkIndex, [&](const fudo::core::ColumnCoord& column, const fudo::sim::WaterLayer& layer) {
            if (layer.Depth < MinVisibleDepth)
            {
                return;
            }
            const int32 band = FindDepthBand(layer.Depth);
            const float height = fudo::sim::GetFilledHeight(layer);
            addBox(column, layer.Floor, height, band);
            const fudo::core::WorldPos surface{
                (column.X + 0.5) * space.CellSize,
                (column.Y + 0.5) * space.CellSize,
                static_cast<double>(layer.Floor) + static_cast<double>(height),
            };
            AddOutline(outlines, FudoConversion::FromFudo(surface), columnSize * OutlineShare / 2.0, DepthBands[static_cast<size_t>(band)].Color);
        });
    }
    Outlines->Flush();
    Outlines->DrawLines(outlines);

    for (int32 band = 0; band < static_cast<int32>(DepthBands.size()); ++band)
    {
        const TArray<FTransform>& boxes = boxesByBand[static_cast<size_t>(band)];
        TObjectPtr<UInstancedStaticMeshComponent>& component = BandComponents[band];
        if (component == nullptr)
        {
            // A band gets its component with its first water
            if (boxes.IsEmpty())
            {
                continue;
            }
            component = Cubes.CreateComponent(*this, GetMaterialInstance(band));
        }
        component->ClearInstances();
        component->AddInstances(boxes, false, true);
    }
}

UMaterialInstanceDynamic* AFudoDebugWaterView::GetMaterialInstance(int32 band)
{
    TObjectPtr<UMaterialInstanceDynamic>& instance = MaterialInstances[band];
    if (instance == nullptr)
    {
        instance = Cubes.CreateMaterial(*this, DepthBands[static_cast<size_t>(band)].Color);
    }
    return instance;
}
