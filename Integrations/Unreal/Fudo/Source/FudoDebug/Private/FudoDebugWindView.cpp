// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoDebugWindView.h"

#include <array>
#include <vector>

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Grid/FudoConversion.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/wind/Wind.h"
#include "fudo/sim/wind/WindVelocity.h"
#include "fudo/world/World.h"

namespace
{
/** The colors of the speed bands, from slow to fast. */
const std::array<FLinearColor, 3> BandColors = {
    FLinearColor(0.0f, 0.8f, 1.0f),
    FLinearColor(0.9f, 0.9f, 0.9f),
    FLinearColor(1.0f, 0.15f, 0.1f),
};

// The edges of the speed bands, as a share of the ambient speed: below SlowShare is slow, above FastShare is fast.

constexpr float SlowShare = 0.5f;
constexpr float FastShare = 1.5f;

/** The speed that a cone a cell long stands for, as a share of the ambient speed. Faster wind is drawn a cell long too. */
constexpr float FullLengthShare = 2.0f;

/** The ambient speed used for the bands and the lengths when there is no ambient wind (m/s). */
constexpr float SpeedWithoutAmbientWind = 1.0f;

/** Slower wind has no cone (m/s). */
constexpr float MinVisibleSpeed = 0.01f;

/** The shortest cone and its width, as a share of the cell, so slow wind is still seen. */
constexpr double MinLengthShare = 0.15;
constexpr double WidthShare = 0.3;
} // namespace

AFudoDebugWindView::AFudoDebugWindView()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
    ConeMesh = cone.Object;
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> material(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    ConeMaterial = material.Object;
}

void AFudoDebugWindView::Update(const UFudoWorldSubsystem& subsystem)
{
    const fudo::world::World* world = subsystem.GetFudoWorld();
    if (world == nullptr || world->GetWind() == nullptr || ConeMesh == nullptr)
    {
        return;
    }
    if (BandComponents.IsEmpty())
    {
        for (const FLinearColor& color : BandColors)
        {
            UMaterialInstanceDynamic* materialInstance = UMaterialInstanceDynamic::Create(ConeMaterial, this);
            materialInstance->SetVectorParameterValue(ColorParameterName, color);
            BandComponents.Add(CreateInstances(ConeMesh, materialInstance));
        }
    }

    const fudo::sim::Wind& wind = *world->GetWind();
    const fudo::core::GridSpace space = wind.GetSpace();
    const fudo::sim::WindVelocity ambient = wind.GetAmbientWind();
    const float ambientLength = FVector3f(ambient.X, ambient.Y, ambient.Z).Length();
    const float referenceSpeed = ambientLength > MinVisibleSpeed ? ambientLength : SpeedWithoutAmbientWind;
    // The engine's cone has its tip toward +Z. It is scaled from its own size, so the size of the mesh does not matter
    const FBox coneBox = ConeMesh->GetBoundingBox();
    const double cellCentimeters = FudoConversion::FromFudoLength(space.CellSize);
    const double widthScale = cellCentimeters * WidthShare / coneBox.GetSize().X;

    std::array<TArray<FTransform>, BandColors.size()> cones;
    std::vector<fudo::sim::WindVelocity> velocities(static_cast<size_t>(fudo::core::GetCellsPerChunk(space)));
    for (int32 chunkIndex = 0; chunkIndex < wind.GetChunkCount(); ++chunkIndex)
    {
        wind.GetVelocities(chunkIndex, velocities);
        const fudo::core::CellCoord firstCell = fudo::core::ChunkToCell(space, wind.GetChunkCoord(chunkIndex));
        for (int32 index = 0; index < static_cast<int32>(velocities.size()); ++index)
        {
            const fudo::core::CellCoord cell = firstCell + fudo::core::IndexToLocal(space, index);
            const float* solidShare = wind.TryGetSolidShare(cell);
            const fudo::sim::WindVelocity& velocity = velocities[static_cast<size_t>(index)];
            const FVector3f direction(velocity.X, velocity.Y, velocity.Z);
            const float speed = direction.Length();
            if ((solidShare != nullptr && *solidShare >= 1.0f) || speed < MinVisibleSpeed)
            {
                continue;
            }
            const float speedShare = speed / referenceSpeed;
            const size_t band = speedShare < SlowShare ? 0 : (speedShare <= FastShare ? 1 : 2);
            const double lengthShare = FMath::Clamp(static_cast<double>(speedShare / FullLengthShare), MinLengthShare, 1.0);
            const FVector scale(widthScale, widthScale, cellCentimeters * lengthShare / coneBox.GetSize().Z);
            const FQuat rotation = FQuat::FindBetweenNormals(FVector::UpVector, FVector(direction / speed));
            const fudo::core::WorldPos center = fudo::core::CellToWorldCenter(space, cell);
            // The center of the cone's box at the center of the cell
            const FVector location = FudoConversion::FromFudo(center) - rotation.RotateVector(coneBox.GetCenter() * scale);
            cones[band].Emplace(rotation, location, scale);
        }
    }
    for (size_t band = 0; band < cones.size(); ++band)
    {
        UInstancedStaticMeshComponent* component = BandComponents[static_cast<int32>(band)];
        component->ClearInstances();
        component->AddInstances(cones[band], false, true);
    }
}
