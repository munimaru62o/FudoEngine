// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Views/FudoDebugCubes.h"
#include "Views/FudoDebugView.h"

#include "FudoDebugWaterView.generated.h"

class UInstancedStaticMeshComponent;
class ULineBatchComponent;
class UMaterialInstanceDynamic;

/**
 * @class AFudoDebugWaterView
 * @brief Draws the water on every column as a box from the ground to the water level, colored by its depth.
 *
 * | Depth | Color |
 * |---|---|
 * | Less than fudo::sim::FullyWetDepth (0.5 cm) | Orange: too thin for a floating thing to float on |
 * | Less than 5 cm | Light blue |
 * | Less than 20 cm | Blue |
 * | Less than 1 m | Dark blue |
 * | 1 m or more | Navy |
 *
 * The water under the ground (e.g. under a bridge or in a tunnel) has boxes too, which end at the ceiling over it.
 * The ground hides them, so the surface of each is also outlined in the same color, with lines drawn over everything.
 * Water under pressure is colored by its whole depth, which is more than the height of its box (see fudo::sim::WaterLayer::Depth).
 *
 * Water thinner than MinVisibleDepth is not drawn.
 * The water changes at every step while it moves, so Update draws every box again.
 * The boxes are opaque, with the same engine material as the terrain view.
 */
UCLASS(NotPlaceable, Transient)
class AFudoDebugWaterView : public AFudoDebugView
{
    GENERATED_BODY()

  public:
    /** Shallower water is not drawn (m). Water that flowed away leaves a film on the ground that gets thinner but never quite disappears. */
    static constexpr float MinVisibleDepth = 0.001f;

  public:
    AFudoDebugWaterView();

  public:
    virtual void Update(const UFudoWorldSubsystem& subsystem) override;

  private:
    /** The material of the boxes of a depth band (see the class). Made at its first use. */
    UMaterialInstanceDynamic* GetMaterialInstance(int32 band);

  private:
    UPROPERTY()
    FFudoDebugCubes Cubes;

    /** The surfaces of the water under the ground. */
    UPROPERTY()
    TObjectPtr<ULineBatchComponent> Outlines;

    /** By depth band. Null until the band is first used. */
    UPROPERTY()
    TArray<TObjectPtr<UMaterialInstanceDynamic>> MaterialInstances;

    /** The boxes of each depth band. Null until the band first has water. */
    UPROPERTY()
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> BandComponents;
};
