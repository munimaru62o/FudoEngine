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
    const FIntVector counts(FMath::Max(PointCounts.X, 1), FMath::Max(PointCounts.Y, 1), FMath::Max(PointCounts.Z, 1));
    const int32 pointCount = counts.X * counts.Y * counts.Z;
    const double massShare = body->GetMass() / pointCount;
    const double weightShare = massShare * -GetWorld()->GetGravityZ();

    // --- The points ---
    // In the box around the mesh without the transform, so they turn and scale with the body
    const FBox box = body->CalcLocalBounds().GetBox();
    const FVector partSize = box.GetSize() / FVector(counts);
    const FTransform& transform = body->GetComponentTransform();
    // The height that a point stands for, upright. A leaning body is treated as if its parts stood upright
    const double pointHeight = partSize.Z * FMath::Abs(transform.GetScale3D().Z);
    // A flat mesh (e.g. a plane) has no volume to float with
    if (pointHeight <= 0.0)
    {
        return;
    }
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
