// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Physics/FudoBuoyancyComponent.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "FudoLog.h"
#include "GameFramework/Actor.h"
#include "World/FudoWater.h"
#include "World/FudoWorldSubsystem.h"

namespace
{
/** How much of the span from bottom to top (cm) is in the water from waterBottom to waterTop. */
double GetSubmergedHeight(double bottom, double top, double waterBottom, double waterTop)
{
    return FMath::Max(FMath::Min(top, waterTop) - FMath::Max(bottom, waterBottom), 0.0);
}
} // namespace

UFudoBuoyancyComponent::UFudoBuoyancyComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    // The forces are added before physics, so the step of this frame uses them
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UFudoBuoyancyComponent::BeginPlay()
{
    Super::BeginPlay();
    UE_CLOG(FindBody() == nullptr,
        LogFudo,
        Warning,
        TEXT("%s: the root component of %s does not simulate physics, so it does not float"),
        *GetName(),
        *GetNameSafe(GetOwner()));
}

void UFudoBuoyancyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    UPrimitiveComponent* body = FindBody();
    const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    const UFudoWater* water = subsystem != nullptr ? subsystem->GetWater() : nullptr;
    if (body == nullptr || water == nullptr)
    {
        return;
    }

    // --- The share of each point ---
    // ClampMax of the property only limits the details panel, so a value set from Blueprint or C++ is limited here
    const FIntVector counts(FMath::Clamp(PointCounts.X, 1, MaxPointsPerAxis),
        FMath::Clamp(PointCounts.Y, 1, MaxPointsPerAxis),
        FMath::Clamp(PointCounts.Z, 1, MaxPointsPerAxis));
    const int32 pointCount = counts.X * counts.Y * counts.Z;
    const double massShare = body->GetMass() / pointCount;
    const double weightShare = massShare * -GetWorld()->GetGravityZ();

    // --- The points ---
    // In the box around the mesh without the transform, so they turn and scale with the body
    const FBox box = body->CalcLocalBounds().GetBox();
    const FVector partSize = box.GetSize() / FVector(counts);
    const FTransform& transform = body->GetComponentTransform();
    // The edges of the part of a point in the world, turned and scaled with the body
    const FVector partEdgeX = transform.TransformVector(FVector(partSize.X, 0.0, 0.0));
    const FVector partEdgeY = transform.TransformVector(FVector(0.0, partSize.Y, 0.0));
    const FVector partEdgeZ = transform.TransformVector(FVector(0.0, 0.0, partSize.Z));
    // A flat mesh (e.g. a plane) has no volume to float with
    if (partEdgeX.IsNearlyZero() || partEdgeY.IsNearlyZero() || partEdgeZ.IsNearlyZero())
    {
        return;
    }
    // The height that a point stands for: from the bottom to the top of its part as it is turned,
    // so the parts of a body lying on its side are as high as they are now, not as they would be standing.
    // A part turned at an angle stands for a little more than its shape, which keeps the height continuous as it turns
    const double pointHeight = FMath::Abs(partEdgeX.Z) + FMath::Abs(partEdgeY.Z) + FMath::Abs(partEdgeZ.Z);
    for (int32 z = 0; z < counts.Z; ++z)
    {
        for (int32 y = 0; y < counts.Y; ++y)
        {
            for (int32 x = 0; x < counts.X; ++x)
            {
                const FVector point = transform.TransformPosition(box.Min + partSize * (FVector(x, y, z) + 0.5));
                FFudoWaterSurface surface;
                if (!water->FindSurface(point, surface))
                {
                    continue;
                }
                // The water is from the ground (Level - Depth) up to the level
                const double submergedHeight =
                    GetSubmergedHeight(point.Z - pointHeight / 2.0, point.Z + pointHeight / 2.0, surface.Level - surface.Depth, surface.Level);
                if (submergedHeight <= 0.0)
                {
                    continue;
                }
                const double submergedRatio = submergedHeight / pointHeight;
                const FVector lift = FVector::UpVector * (weightShare * Buoyancy * submergedRatio);
                const FVector drag = (surface.Velocity - body->GetPhysicsLinearVelocityAtPoint(point)) * (massShare * WaterDrag * submergedRatio);
                body->AddForceAtLocation(lift + drag, point);
            }
        }
    }
}

UPrimitiveComponent* UFudoBuoyancyComponent::FindBody() const
{
    UPrimitiveComponent* body = Cast<UPrimitiveComponent>(GetOwner()->GetRootComponent());
    return body != nullptr && body->IsSimulatingPhysics() ? body : nullptr;
}
