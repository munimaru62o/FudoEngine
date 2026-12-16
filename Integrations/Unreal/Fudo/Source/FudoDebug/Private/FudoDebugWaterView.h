// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "FudoDebugView.h"

#include "FudoDebugWaterView.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;

/**
 * @class AFudoDebugWaterView
 * @brief Draws the water on every column as a box from the ground to the water level.
 *
 * The water changes at every step while it moves, so Update rebuilds every chunk that has water.
 * The boxes are opaque, with the same engine material as the terrain view.
 */
UCLASS(NotPlaceable, Transient)
class AFudoDebugWaterView : public AFudoDebugView
{
    GENERATED_BODY()

  public:
    AFudoDebugWaterView();

  public:
    virtual void Update(const UFudoWorldSubsystem& subsystem) override;

  private:
    /** The material of the water. Made at the first call. */
    UMaterialInstanceDynamic* GetMaterialInstance();

  private:
    UPROPERTY()
    TObjectPtr<UMaterialInterface> CubeMaterial;

    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> MaterialInstance;

    /** The boxes of each water chunk, in the order of fudo::sim::Water::GetDepthView. */
    UPROPERTY()
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> ChunkComponents;
};
