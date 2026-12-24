// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Rendering/FudoLowerWaterSurfaceComponent.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "RenderUtils.h"
#include "StaticMeshAttributes.h"

#include <algorithm>
#include <span>

#include "FudoConversion.h"
#include "FudoLog.h"
#include "Rendering/FudoFloatTexture.h"
#include "Rendering/FudoWaterMaterial.h"
#include "Rendering/FudoWaterParametersComponent.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/core/space/ColumnSpace.h"
#include "fudo/sim/water/LowerWaterSurface.h"
#include "fudo/sim/water/Water.h"

namespace
{
/** The columns that a plate goes past its chunk on each side: into the wall next to the water, and one more where it fades out. */
constexpr int32 ColumnsPastChunk = 2;
// The shader reads up to 2 columns away from a vertex
static_assert(ColumnsPastChunk + 2 <= fudo::sim::LowerSurfaceBorder);

/** The plates in a row of the textures, if they are not too large for that many. */
constexpr int32 PreferredPlatesPerRow = 16;

/**
 * The most plates that are drawn. About as many as can be found in real time: 1000 take almost a whole step of 1/30 s.
 * A level that needs more most likely has far more wet passages than intended.
 */
constexpr int32 MaxPlates = 1024;

/** A flat mesh with one vertex at the center of each column of a chunk and of ColumnsPastChunk around it. The middle of the chunk is at 0. */
UStaticMesh* CreatePlateMesh(UObject* owner, int32 chunkColumns, double columnSize)
{
    const FName slotName(TEXT("Water"));
    const int32 verticesPerSide = chunkColumns + 2 * ColumnsPastChunk;

    FMeshDescription description;
    FStaticMeshAttributes attributes(description);
    attributes.Register();
    const FPolygonGroupID polygonGroup = description.CreatePolygonGroup();
    attributes.GetPolygonGroupMaterialSlotNames()[polygonGroup] = slotName;

    // --- Vertices ---
    TArray<FVertexInstanceID> vertices;
    vertices.Reserve(verticesPerSide * verticesPerSide);
    for (int32 y = 0; y < verticesPerSide; ++y)
    {
        for (int32 x = 0; x < verticesPerSide; ++x)
        {
            const FVector2D place = (FVector2D(x, y) + 0.5 - 0.5 * verticesPerSide) * columnSize;
            const FVertexID vertex = description.CreateVertex();
            attributes.GetVertexPositions()[vertex] = FVector3f(static_cast<float>(place.X), static_cast<float>(place.Y), 0.0f);
            const FVertexInstanceID instance = description.CreateVertexInstance(vertex);
            attributes.GetVertexInstanceNormals()[instance] = FVector3f::UpVector;
            attributes.GetVertexInstanceTangents()[instance] = FVector3f::ForwardVector;
            attributes.GetVertexInstanceBinormalSigns()[instance] = 1.0f;
            vertices.Add(instance);
        }
    }

    // --- Triangles ---
    // Two for each square between four vertices, facing up
    for (int32 y = 0; y + 1 < verticesPerSide; ++y)
    {
        for (int32 x = 0; x + 1 < verticesPerSide; ++x)
        {
            const int32 corner = y * verticesPerSide + x;
            const int32 nextX = corner + 1;
            const int32 nextY = corner + verticesPerSide;
            description.CreateTriangle(polygonGroup, { vertices[corner], vertices[nextY], vertices[nextX] });
            description.CreateTriangle(polygonGroup, { vertices[nextX], vertices[nextY], vertices[nextY + 1] });
        }
    }

    // --- Mesh ---
    UStaticMesh* mesh = NewObject<UStaticMesh>(owner);
    mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr, slotName));
    mesh->bSupportRayTracing = false;
    // The mesh is flat and the material moves its vertices up and down, so its own bounds would not cover the water
    const FVector extension(0.0, 0.0, verticesPerSide * columnSize);
    mesh->SetPositiveBoundsExtension(extension);
    mesh->SetNegativeBoundsExtension(extension);
    UStaticMesh::FBuildMeshDescriptionsParams params;
    params.bMarkPackageDirty = false;
    params.bCommitMeshDescription = false;
    params.bFastBuild = true; // The only way in a packaged game
    mesh->BuildFromMeshDescriptions({ &description }, params);
    return mesh;
}
} // namespace

UFudoLowerWaterSurfaceComponent::UFudoLowerWaterSurfaceComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

bool UFudoLowerWaterSurfaceComponent::IsLowerSurfaceMesh(const UActorComponent& component)
{
    // See AddPlate
    return component.GetOuter()->IsA<UFudoLowerWaterSurfaceComponent>();
}

void UFudoLowerWaterSurfaceComponent::BeginPlay()
{
    Super::BeginPlay();

    if (Material == nullptr || !FudoWaterMaterial::HasTextureParameter(*Material, UFudoWaterParametersComponent::SurfaceParameterName))
    {
        UE_LOG(LogFudo,
            Warning,
            TEXT("%s: Material is not set, or does not read the water (the texture parameter %s). The water under bridges and in tunnels is not "
                 "drawn"),
            *GetPathName(),
            *UFudoWaterParametersComponent::SurfaceParameterName.ToString());
        return;
    }
    UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    if (subsystem == nullptr || subsystem->GetWater() == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: there is no water to draw"), *GetPathName());
        return;
    }
    if (SetUp(*subsystem->GetFudoWorld()->GetWater()))
    {
        SteppedHandle = subsystem->OnStepped.AddUObject(this, &UFudoLowerWaterSurfaceComponent::UpdatePlates);
        // There can be water already if this was added during play.
        // Without its plates, the water at the entrances would be hidden until the next step
        UpdatePlates();
        subsystem->GetWater()->SetLowerSurfaceDrawn(true);
    }
}

void UFudoLowerWaterSurfaceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    if (subsystem != nullptr && SteppedHandle.IsValid())
    {
        subsystem->OnStepped.Remove(SteppedHandle);
        SteppedHandle.Reset();
        if (subsystem->GetWater() != nullptr)
        {
            subsystem->GetWater()->SetLowerSurfaceDrawn(false);
        }
    }
    // The actor can go on without this component, or begin play again (e.g. in a level that is streamed in again)
    for (const FFudoLowerWaterPlate& plate : Plates)
    {
        plate.Mesh->DestroyComponent();
    }
    Plates.Empty();
    PlatesBySurface.Empty();
    SurfacePixels.Empty();
    OtherHeightsPixels.Empty();
    SurfaceTexture = nullptr;
    OtherHeightsTexture = nullptr;
    Super::EndPlay(EndPlayReason);
}

bool UFudoLowerWaterSurfaceComponent::SetUp(const fudo::sim::Water& water)
{
    const fudo::core::ColumnSpace space = water.GetSpace();
    const int32 maxTextureSize = static_cast<int32>(GetMax2DTextureDimension());
    ChunkColumns = fudo::core::GetChunkSizeInCells(space);
    PlateColumns = fudo::sim::GetLowerSurfaceSize(space);
    ColumnSize = FudoConversion::FromFudoLength(space.CellSize);
    PlatesPerRow = FMath::Min(PreferredPlatesPerRow, maxTextureSize / PlateColumns);
    if (PlatesPerRow == 0)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("%s: a chunk of the water has %d columns along a side, more than a texture can have (%d)"),
            *GetPathName(),
            ChunkColumns,
            maxTextureSize);
        return false;
    }
    MaxPlateRows = FMath::Min(FMath::DivideAndRoundUp(MaxPlates, PlatesPerRow), maxTextureSize / PlateColumns);
    PlateMesh = CreatePlateMesh(this, ChunkColumns, ColumnSize);
    return true;
}

void UFudoLowerWaterSurfaceComponent::UpdatePlates()
{
    const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    const fudo::world::World* fudoWorld = subsystem != nullptr ? subsystem->GetFudoWorld() : nullptr;
    const fudo::sim::Water* water = fudoWorld != nullptr ? fudoWorld->GetWater() : nullptr;
    if (water == nullptr)
    {
        return;
    }

    // --- The surfaces that there are now ---
    for (FFudoLowerWaterPlate& plate : Plates)
    {
        plate.bIsFound = false;
    }
    for (int32 i = 0; i < water->GetChunkCount(); ++i)
    {
        const fudo::core::ColumnChunkCoord chunk = water->GetDepthView(i).GetCoord();
        int32 number = 0;
        water->ForEachLowerSurface(i, [&](std::span<const fudo::sim::LowerSurfaceColumn> columns) {
            if (const int32 index = FindOrAddPlate(FIntVector(chunk.X, chunk.Y, number)); index != INDEX_NONE)
            {
                UpdatePlate(index, columns);
            }
            ++number;
        });
    }

    // --- The ones that are gone ---
    for (FFudoLowerWaterPlate& plate : Plates)
    {
        if (plate.Surface.IsSet() && !plate.bIsFound)
        {
            PlatesBySurface.Remove(*plate.Surface);
            plate.Surface.Reset();
            plate.Mesh->SetVisibility(false);
        }
    }
    if (!PlatesBySurface.IsEmpty())
    {
        UpdateTextures();
    }
}

int32 UFudoLowerWaterSurfaceComponent::FindOrAddPlate(const FIntVector& surface)
{
    if (const int32* found = PlatesBySurface.Find(surface); found != nullptr)
    {
        return *found;
    }
    int32 index = Plates.IndexOfByPredicate([](const FFudoLowerWaterPlate& plate) { return !plate.Surface.IsSet(); });
    if (index == INDEX_NONE)
    {
        if (Plates.Num() >= PlatesPerRow * MaxPlateRows)
        {
            if (!bHasReportedFull)
            {
                bHasReportedFull = true;
                // Not check(): it depends on the level and on what is dug in it, and the game can go on
                ensureAlwaysMsgf(false,
                    TEXT("%s: more than %d surfaces of water under the ground. The others are not drawn, and can leave holes at their entrances"),
                    *GetPathName(),
                    Plates.Num());
            }
            return INDEX_NONE;
        }
        index = Plates.Num();
        AddPlate();
    }

    // --- Its place ---
    FFudoLowerWaterPlate& plate = Plates[index];
    plate.Surface = surface;
    PlatesBySurface.Add(surface, index);
    // UpdatePlate moves it to the height of the water
    const FVector2D middle = (FVector2D(surface.X, surface.Y) + 0.5) * ChunkColumns * ColumnSize;
    plate.Mesh->SetWorldLocation(FVector(middle, 0.0));
    plate.Mesh->SetVisibility(true);
    SetPlateParameters(index);
    return index;
}

void UFudoLowerWaterSurfaceComponent::AddPlate()
{
    FFudoLowerWaterPlate& plate = Plates.AddDefaulted_GetRef();
    plate.Material = UMaterialInstanceDynamic::Create(Material, this);
    // Belongs to the actor too, since this component does. IsLowerSurfaceMesh finds it by its outer object
    plate.Mesh = NewObject<UStaticMeshComponent>(this);
    plate.Mesh->SetMobility(EComponentMobility::Movable);
    plate.Mesh->SetStaticMesh(PlateMesh);
    plate.Mesh->SetMaterial(0, plate.Material);
    plate.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    plate.Mesh->SetCastShadow(false);
    plate.Mesh->bAffectDynamicIndirectLighting = false;
    plate.Mesh->bAffectDistanceFieldLighting = false;
    // Its place is that of the water, wherever the actor is
    plate.Mesh->SetUsingAbsoluteLocation(true);
    plate.Mesh->SetUsingAbsoluteRotation(true);
    plate.Mesh->SetUsingAbsoluteScale(true);
    plate.Mesh->SetupAttachment(GetOwner()->GetRootComponent());
    plate.Mesh->RegisterComponent();

    // A row of plates more in the pixels, if this one is the first in it
    const int32 rowCount = FMath::DivideAndRoundUp(Plates.Num(), PlatesPerRow);
    const int32 pixelCount = rowCount * PlatesPerRow * PlateColumns * PlateColumns;
    SurfacePixels.SetNumZeroed(pixelCount);
    OtherHeightsPixels.SetNumZeroed(pixelCount);
}

void UFudoLowerWaterSurfaceComponent::UpdatePlate(int32 index, std::span<const fudo::sim::LowerSurfaceColumn> columns)
{
    // --- The pixels ---
    const FIntPoint firstPixel = GetFirstPixel(index);
    const int32 width = PlatesPerRow * PlateColumns;
    float lowest = TNumericLimits<float>::Max();
    float highest = TNumericLimits<float>::Lowest();
    for (int32 y = 0; y < PlateColumns; ++y)
    {
        for (int32 x = 0; x < PlateColumns; ++x)
        {
            const fudo::sim::LowerSurfaceColumn& column = columns[y * PlateColumns + x];
            const FVector velocity = FudoConversion::FromFudoWaterVelocity(column.Velocity);
            const float level = static_cast<float>(FudoConversion::FromFudoLength(column.Level));
            const int32 pixel = (firstPixel.Y + y) * width + firstPixel.X + x;
            SurfacePixels[pixel] = FLinearColor(level,
                static_cast<float>(FudoConversion::FromFudoLength(column.Depth)),
                static_cast<float>(velocity.X),
                static_cast<float>(velocity.Y));
            OtherHeightsPixels[pixel] = FudoWaterMaterial::MakeOtherHeights(column.OtherHeights);
            if (column.Depth > 0.0f)
            {
                lowest = std::min(lowest, level);
                highest = std::max(highest, level);
            }
        }
    }

    // --- The height ---
    // The material puts the vertices at the level, so the height of the mesh is only for the engine, to skip and to sort what it draws.
    // It moves only when the water is far from it: at each step, the engine would take it for a moving object
    FFudoLowerWaterPlate& plate = Plates[index];
    plate.bIsFound = true;
    const double middle = 0.5 * (static_cast<double>(lowest) + highest);
    const double maxDistance = 0.5 * ChunkColumns * ColumnSize;
    if (FVector location = plate.Mesh->GetComponentLocation(); FMath::Abs(middle - location.Z) > maxDistance)
    {
        location.Z = middle;
        plate.Mesh->SetWorldLocation(location);
    }
}

void UFudoLowerWaterSurfaceComponent::UpdateTextures()
{
    const int32 width = PlatesPerRow * PlateColumns;
    const int32 height = SurfacePixels.Num() / width;
    if (SurfaceTexture == nullptr || SurfaceTexture->GetSizeY() < height)
    {
        // Twice as many rows as needed, so digging a long tunnel does not make new textures again and again
        const FIntPoint size(width, FMath::Min(2 * height, MaxPlateRows * PlateColumns));
        SurfaceTexture = FudoFloatTexture::Create(size, PF_A32B32G32R32F, TF_Bilinear, TEXT("FudoLowerWaterSurface"));
        OtherHeightsTexture = FudoFloatTexture::Create(size, PF_G32R32F, TF_Nearest, TEXT("FudoLowerWaterOtherHeights"));
        for (int32 i = 0; i < Plates.Num(); ++i)
        {
            SetPlateParameters(i);
        }
    }
    FudoFloatTexture::WriteRows(*SurfaceTexture, SurfacePixels);
    FudoFloatTexture::WriteRows(*OtherHeightsTexture, OtherHeightsPixels);
}

void UFudoLowerWaterSurfaceComponent::SetPlateParameters(int32 index)
{
    const FFudoLowerWaterPlate& plate = Plates[index];
    if (SurfaceTexture == nullptr || !plate.Surface.IsSet())
    {
        // Set when there is a texture and a surface
        return;
    }
    // The area that the whole texture would cover if the pixels of this plate are at its columns.
    // So the shader needs nothing else to find them, and the material can be the same as for the water on top of the ground
    const FIntPoint firstPixel = GetFirstPixel(index);
    const FVector2D firstColumn = FVector2D(plate.Surface->X, plate.Surface->Y) * ChunkColumns - fudo::sim::LowerSurfaceBorder;
    const FVector2D min = (firstColumn - FVector2D(firstPixel)) * ColumnSize;
    const FVector2D size = FVector2D(SurfaceTexture->GetSizeX(), SurfaceTexture->GetSizeY()) * ColumnSize;
    FudoWaterMaterial::SetParameters(*plate.Material, SurfaceTexture, OtherHeightsTexture, FBox2D(min, min + size));
}
