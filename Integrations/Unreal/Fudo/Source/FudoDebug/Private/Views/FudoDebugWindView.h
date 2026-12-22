// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Views/FudoDebugView.h"

#include "FudoDebugWindView.generated.h"

class ULineBatchComponent;

/**
 * @class AFudoDebugWindView
 * @brief Draws the wind in every cell as an arrow of thin lines that points where the air goes (see FFudoDebugArrows).
 *
 * The colors and the lengths compare the wind with the ambient wind:
 * cyan where it is sheltered (e.g. behind a wall), white at the ambient wind, and red at twice it (e.g. over a ridge).
 * Cells that the terrain fills completely have no arrow.
 *
 * Update draws every arrow again.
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
    TObjectPtr<ULineBatchComponent> Lines;
};
