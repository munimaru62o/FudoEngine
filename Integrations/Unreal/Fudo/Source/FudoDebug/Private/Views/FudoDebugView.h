// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "FudoDebugView.generated.h"

class UFudoWorldSubsystem;

/**
 * @class AFudoDebugView
 * @brief The base of the actors that draw one part of the Fudo world, to show what it holds.
 *
 * Spawned by UFudoDebugSubsystem, not placed in levels: this module is left out of shipping builds.
 * How a view draws is up to it: with cubes (see AFudoDebugCubeView), or with arrows (see FFudoDebugArrows).
 */
UCLASS(Abstract, NotPlaceable, Transient)
class AFudoDebugView : public AActor
{
    GENERATED_BODY()

  public:
    AFudoDebugView();

  public:
    /** Draws the current state of the Fudo world of subsystem. Does nothing if it has none. */
    virtual void Update(const UFudoWorldSubsystem& subsystem) PURE_VIRTUAL(AFudoDebugView::Update, );
};
