// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "FudoDebugView.generated.h"

class UFudoWorldSubsystem;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;

/**
 * @class AFudoDebugView
 * @brief The base of the actors that draw one part of the Fudo world (e.g. with cubes), to show what it holds.
 *
 * Spawned by UFudoDebugSubsystem, not placed in levels: this module is left out of shipping builds.
 * The cubes use the engine's basic cube, so a project needs no assets of its own for them.
 */
UCLASS(Abstract, NotPlaceable, Transient)
class AFudoDebugView : public AActor
{
    GENERATED_BODY()

  protected:
    /** The vector parameter of the engine's simple materials that sets their color. */
    static const FName ColorParameterName;

  public:
    AFudoDebugView();

  public:
    /** Draws the current state of the Fudo world of subsystem. Does nothing if it has none. */
    virtual void Update(const UFudoWorldSubsystem& subsystem) PURE_VIRTUAL(AFudoDebugView::Update, );

  protected:
    /** Adds a component to this actor that draws cubes. It starts without any. */
    UInstancedStaticMeshComponent* CreateCubes(UMaterialInterface* material);

    /** The edge of a cube that is not scaled, in centimeters. */
    double GetCubeSize() const;

  private:
    UPROPERTY()
    TObjectPtr<UStaticMesh> CubeMesh;
};
