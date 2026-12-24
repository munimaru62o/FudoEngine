// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"

#include "FudoBuoyancyComponent.generated.h"

class UPrimitiveComponent;

/**
 * @class UFudoBuoyancyComponent
 * @brief Makes its actor float on the water of the Fudo world and be carried by its flow.
 *
 * Add it to an actor whose root component simulates physics (e.g. a Static Mesh Actor with Simulate Physics on).
 * The box around the root component's mesh is divided into PointCounts parts, with a point at the center of each.
 * Every frame before physics, each point asks the water at its place (UFudoWater::FindSurface), and the body gets at that point:
 * - A force up for the part of the point that is under the water, so a body that leans rights itself.
 *   With all of it under the water, the points together lift Buoyancy times the weight of the body.
 * - A force toward the speed of the water, for the same part: it carries the body with the flow,
 *   and calms its bobbing and turning, since the speed of a point includes them (WaterDrag).
 * It also floats under bridges and in tunnels, on the water there.
 * The forces scale with the mass of the body, so a heavier body floats and moves the same way.
 * Gravity is the gravity of the level, which the Fudo world and Chaos use too.
 *
 * @note A round body (a log, a ball) floats a little higher than its shape would,
 *       since the corners of its box, which are outside of it, count as part of it.
 *       A body turned at an angle (not upright, on its side or upside down) floats a little deeper,
 *       since each point stands for the height of its part from bottom to top, which is more than its shape at an angle.
 */
UCLASS(ClassGroup = (Fudo), meta = (BlueprintSpawnableComponent))
class FUDORUNTIME_API UFudoBuoyancyComponent : public UActorComponent
{
    GENERATED_BODY()

  public:
    /** The most points along each axis, so a value set from Blueprint or C++ cannot stall the frame (at most 512 points). */
    static constexpr int32 MaxPointsPerAxis = 8;

  public:
    UFudoBuoyancyComponent();

  public:
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

  protected:
    virtual void BeginPlay() override;

  private:
    /** The root component of the owner if it simulates physics, or null. */
    UPrimitiveComponent* FindBody() const;

  public:
    /**
     * How many times the weight of the body the water lifts when all of it is under the water.
     * Below 1 it sinks, 1 floats just under the surface, and 2 floats with half of its box under the water.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fudo|Buoyancy", meta = (ClampMin = "0"))
    float Buoyancy = 2.0f;

    /**
     * How fast the body takes the speed of the water around it, per second (1/s), for the part of it under the water.
     * Larger values carry it with the flow sooner and calm its bobbing and turning sooner.
     * Keep it well below the frames per second (e.g. under 10): at that rate a frame would overshoot the speed of the water.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fudo|Buoyancy", meta = (ClampMin = "0"))
    float WaterDrag = 1.0f;

    /**
     * How many points along X, Y and Z of the box around the mesh. More points follow the water more closely, and cost more.
     * Values outside 1 to MaxPointsPerAxis are used as the nearest of them (ClampMax is the same as MaxPointsPerAxis).
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fudo|Buoyancy", meta = (ClampMin = "1", ClampMax = "8"))
    FIntVector PointCounts = FIntVector(2, 2, 2);
};
