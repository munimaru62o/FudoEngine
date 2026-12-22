// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Views/FudoDebugView.h"

#include "FudoDebugCubeView.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/**
 * @class AFudoDebugCubeView
 * @brief The base of the views that draw with colored cubes (e.g. the terrain).
 *
 * The cubes use the engine's basic cube and material, so a project needs no assets of its own for them.
 */
UCLASS(Abstract, NotPlaceable, Transient)
class AFudoDebugCubeView : public AFudoDebugView
{
    GENERATED_BODY()

  public:
    AFudoDebugCubeView();

  protected:
    /** Adds a component to this actor that draws cubes. It starts without any. */
    UInstancedStaticMeshComponent* CreateCubes(UMaterialInterface* material);

    /** Makes a material that draws the cubes in a color. The caller has to keep it. */
    UMaterialInstanceDynamic* CreateCubeMaterial(const FLinearColor& color);

    /** The edge of a cube that is not scaled, in centimeters. */
    double GetCubeSize() const;

  private:
    UPROPERTY()
    TObjectPtr<UStaticMesh> CubeMesh;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> CubeMaterial;
};
