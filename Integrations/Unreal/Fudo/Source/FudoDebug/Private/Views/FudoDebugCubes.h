// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "FudoDebugCubes.generated.h"

class AActor;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/**
 * @struct FFudoDebugCubes
 * @brief Makes the components and the materials that a view draws colored cubes with (e.g. the cells of the terrain).
 *
 * The cubes use the engine's basic cube and material, so a project needs no assets of its own for them.
 *
 * Usage:
 * @code
 * UPROPERTY()
 * FFudoDebugCubes Cubes;   // A member of the view. As a UPROPERTY, so the mesh and the material stay loaded
 *
 * Cubes.Load();            // In the constructor of the view
 *
 * UMaterialInstanceDynamic* material = Cubes.CreateMaterial(*this, color);
 * UInstancedStaticMeshComponent* component = Cubes.CreateComponent(*this, material);
 * component->AddInstances(transforms, false, true);   // Scaled by the wanted size / Cubes.GetSize()
 * @endcode
 */
USTRUCT()
struct FFudoDebugCubes
{
    GENERATED_BODY()

    /**
     * Loads the engine's cube and material. The other functions need them.
     *
     * @warning Only call it in the constructor of a UObject, the only place where ConstructorHelpers can be used.
     *          For the same reason, the constructor of this struct cannot do it: UE also makes structs outside of those.
     */
    void Load();

    /** Adds a component to owner that draws cubes. It starts without any. */
    UInstancedStaticMeshComponent* CreateComponent(AActor& owner, UMaterialInterface* material) const;

    /** Makes a material that draws the cubes in a color. The caller has to keep it (e.g. in a UPROPERTY). */
    UMaterialInstanceDynamic* CreateMaterial(AActor& owner, const FLinearColor& color) const;

    /** The edge of a cube that is not scaled, in centimeters. */
    double GetSize() const;

  private:
    UPROPERTY()
    TObjectPtr<UStaticMesh> Mesh;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> Material;
};
