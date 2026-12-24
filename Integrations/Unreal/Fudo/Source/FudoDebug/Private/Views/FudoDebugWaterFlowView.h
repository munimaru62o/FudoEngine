// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Views/FudoDebugView.h"

#include "FudoDebugWaterFlowView.generated.h"

class ULineBatchComponent;

/**
 * @class AFudoDebugWaterFlowView
 * @brief Draws the flow of the water on every column as an arrow of thin lines just above the water level (see FFudoDebugArrows).
 *
 * The colors and the lengths compare the flow with ReferenceSpeed: cyan where it is still, white at ReferenceSpeed, and red at twice it.
 * Columns with less water than AFudoDebugWaterView::MinVisibleDepth have no arrow.
 * The arrows are a little above the water level, so they show over the boxes of the water view.
 * The water under the ground (e.g. under a bridge or in a tunnel) has arrows too. They are drawn over everything, since the ground would hide them.
 *
 * Update draws every arrow again.
 */
UCLASS(NotPlaceable, Transient)
class AFudoDebugWaterFlowView : public AFudoDebugView
{
    GENERATED_BODY()

  public:
    /** The speed drawn white (cm/s): a brisk stream. The water has no ambient speed to compare with, unlike the wind. */
    static constexpr double ReferenceSpeed = 100.0;

    /** How far above the water level the arrows are (cm), so the top faces of the water view's boxes do not hide them. */
    static constexpr double HeightAboveLevel = 5.0;

  public:
    AFudoDebugWaterFlowView();

  public:
    virtual void Update(const UFudoWorldSubsystem& subsystem) override;

  private:
    UPROPERTY()
    TObjectPtr<ULineBatchComponent> Lines;
};
