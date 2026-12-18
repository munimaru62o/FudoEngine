// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "FudoDebugView.h"

#include "FudoDebugWindView.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;

/**
 * @class AFudoDebugWindView
 * @brief Draws the wind in every cell as a cone that points where the air goes.
 *
 * - The length of a cone grows with the speed, up to a cell at twice the ambient wind.
 * - The color says how fast it is compared with the ambient wind:
 *   cyan where it is much slower (e.g. sheltered behind a hill), white near it, and red where it is much faster (e.g. over a ridge).
 * - Cells that the terrain fills completely, and cells with almost no wind, have no cone.
 *
 * The wind changes at every step, so Update rebuilds every cone.
 */
UCLASS(NotPlaceable, Transient)
class AFudoDebugWindView : public AFudoDebugView
{
    GENERATED_BODY()

  public:
    AFudoDebugWindView();

  public:
    virtual void Update(const UFudoWorldSubsystem& subsystem) override;

  private:
    UPROPERTY()
    TObjectPtr<UStaticMesh> ConeMesh;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> ConeMaterial;

    /** The cones of each speed band: slower than the ambient wind, near it, and faster. Made at the first Update. */
    UPROPERTY()
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> BandComponents;
};
