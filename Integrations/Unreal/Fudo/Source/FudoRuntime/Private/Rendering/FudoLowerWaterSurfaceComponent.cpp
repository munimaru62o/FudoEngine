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
#include "StaticMeshAttributes.h"

#include "FudoLog.h"
#include "Rendering/FudoWaterMaterial.h"
#include "Rendering/FudoWaterParametersComponent.h"
#include "World/FudoLowerWaterTextures.h"
#include "World/FudoWater.h"
#include "World/FudoWorldSubsystem.h"

#include "fudo/sim/water/LowerWaterSurface.h"

namespace
{
/** The columns that a plate goes past its chunk on each side: into the wall next to the water, and one more where it fades out. */
constexpr int32 ColumnsPastChunk = 2;
// The shader reads up to 2 columns away from a vertex
static_assert(ColumnsPastChunk + 2 <= fudo::sim::LowerSurfaceBorder);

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
    UFudoLowerWaterTextures* textures = subsystem->GetWater()->GetLowerTextures();
    if (textures == nullptr)
    {
        // Logged there
        return;
    }
    PlateMesh = CreatePlateMesh(this, textures->GetChunkColumns(), textures->GetColumnSize());
    SteppedHandle = subsystem->OnStepped.AddUObject(this, &UFudoLowerWaterSurfaceComponent::UpdatePlates);
    // There can be water already if this was added during play.
    // Without its plates, the water at the entrances would be hidden until the next step
    UpdatePlates();
    subsystem->GetWater()->SetLowerSurfaceDrawn(true);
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
    Super::EndPlay(EndPlayReason);
}

void UFudoLowerWaterSurfaceComponent::UpdatePlates()
{
    const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    UFudoLowerWaterTextures* textures =
        subsystem != nullptr && subsystem->GetWater() != nullptr ? subsystem->GetWater()->GetLowerTextures() : nullptr;
    if (textures == nullptr)
    {
        return;
    }
    // Replaced by a larger one when there are more tiles. It covers another area then, so every plate needs its parameters again
    const bool isTextureNew = SurfaceTexture != textures->GetSurfaceTexture();
    SurfaceTexture = textures->GetSurfaceTexture();
    const TArray<FFudoLowerWaterTile>& tiles = textures->GetTiles();
    while (Plates.Num() < tiles.Num())
    {
        AddPlate();
    }
    for (int32 i = 0; i < tiles.Num(); ++i)
    {
        const FFudoLowerWaterTile& tile = tiles[i];
        FFudoLowerWaterPlate& plate = Plates[i];
        const bool isSurfaceNew = plate.Surface != tile.Surface;
        plate.Surface = tile.Surface;
        if (isSurfaceNew)
        {
            plate.Mesh->SetVisibility(tile.Surface.IsSet());
        }
        if (!tile.Surface.IsSet())
        {
            continue;
        }
        if (isSurfaceNew || isTextureNew)
        {
            FudoWaterMaterial::SetParameters(*plate.Material, SurfaceTexture, textures->GetHeightsTexture(), textures->GetTileBounds(i));
        }
        PlacePlate(plate, tile, textures->GetChunkColumns() * textures->GetColumnSize(), isSurfaceNew);
    }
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
    plate.Mesh->SetVisibility(false);
    plate.Mesh->bAffectDynamicIndirectLighting = false;
    plate.Mesh->bAffectDistanceFieldLighting = false;
    // Its place is that of the water, wherever the actor is
    plate.Mesh->SetUsingAbsoluteLocation(true);
    plate.Mesh->SetUsingAbsoluteRotation(true);
    plate.Mesh->SetUsingAbsoluteScale(true);
    plate.Mesh->SetupAttachment(GetOwner()->GetRootComponent());
    plate.Mesh->RegisterComponent();
}

void UFudoLowerWaterSurfaceComponent::PlacePlate(
    const FFudoLowerWaterPlate& plate, const FFudoLowerWaterTile& tile, double chunkSize, bool isSurfaceNew)
{
    const FVector2D middle = (FVector2D(tile.Surface->X, tile.Surface->Y) + 0.5) * chunkSize;
    const double height = 0.5 * (static_cast<double>(tile.LowestLevel) + tile.HighestLevel);
    // The material puts the vertices at the level, so the height of the mesh is only for the engine, to skip and to sort what it draws.
    // It moves only when the water is far from it: at each step, the engine would take it for a moving object
    if (isSurfaceNew || FMath::Abs(height - plate.Mesh->GetComponentLocation().Z) > 0.5 * chunkSize)
    {
        plate.Mesh->SetWorldLocation(FVector(middle, height));
    }
}
