// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Placement/FudoPlacementComponent.h"

#include "FudoWindForceComponent.generated.h"

class UArrowComponent;

/**
 * @class UFudoWindForceComponent
 * @brief A force on the wind, e.g. a fan or a vent: pulls the wind inside its box toward a speed along the forward direction of the component.
 *
 * An arrow shows the direction in the editor. Turn the component to change it.
 * Every wind cell whose center is inside the box must be inside the area of the wind (AFudoWindArea).
 * The wind cells are large (UFudoSettings::WindCellSize), so make the box at least one cell across.
 * See UFudoPlacementComponent for when it is placed, and UFudoWind::AddForce.
 */
UCLASS(ClassGroup = (Fudo), meta = (BlueprintSpawnableComponent, DisplayName = "Fudo Wind Force"))
class FUDORUNTIME_API UFudoWindForceComponent : public UFudoPlacementComponent
{
    GENERATED_BODY()

  public:
    UFudoWindForceComponent();

  public:
    UFUNCTION(BlueprintPure, Category = "Fudo|Wind")
    float GetSpeed() const { return Speed; }

    /** Changes the speed it pulls the wind toward (cm/s), from when the wind is next calculated. */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Wind")
    void SetSpeed(float NewSpeed);

    UFUNCTION(BlueprintPure, Category = "Fudo|Wind")
    float GetRate() const { return Rate; }

    /** Changes how fast it pulls the wind toward the speed (1/s), from when the wind is next calculated. */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Wind")
    void SetRate(float NewRate);

  protected:
#if WITH_EDITOR
    virtual void OnRegister() override;
    virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;
#endif

    virtual int32 PlaceInFudoWorld(const UFudoWorldSubsystem& subsystem, const FBox& box) override;
    virtual void RemoveFromFudoWorld(const UFudoWorldSubsystem& subsystem, int32 id) override;

  protected:
    /** The speed it pulls the wind toward. The wind stays slower where the air cannot flow freely. */
    UPROPERTY(EditAnywhere, Category = "Fudo", meta = (ClampMin = "0.0", Units = "CentimetersPerSecond"))
    float Speed = 500.0f;

    /** How fast it pulls the wind toward Speed (1/s): at 2, the gap shrinks to about 37% in 0.5 seconds. More than 0. */
    UPROPERTY(EditAnywhere, Category = "Fudo", meta = (ClampMin = "0.01"))
    float Rate = 2.0f;

  private:
#if WITH_EDITORONLY_DATA
    /** Shows the direction in the editor. Not made in a game world. */
    UPROPERTY(Transient)
    TObjectPtr<UArrowComponent> DirectionArrow;
#endif
};
