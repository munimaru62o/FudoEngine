// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Templates/SubclassOf.h"

#include "FudoDebugSubsystem.generated.h"

class AFudoDebugView;

/**
 * @class UFudoDebugSubsystem
 * @brief Draws the parts of the Fudo world whose console variables are 1.
 *
 * | Console variable | What it shows |
 * |---|---|
 * | Fudo.Debug.ShowTerrain | Every filled cell as a cube, colored by material |
 * | Fudo.Debug.ShowWater | The water on each column as a box colored by depth, orange where it is too thin for a floating thing to float on |
 * | Fudo.Debug.ShowWaterFlow | The flow of the water on each column as an arrow of lines just above the water level, colored by speed |
 * | Fudo.Debug.ShowWind | The wind in each cell as an arrow of lines that points where the air goes, colored by speed |
 *
 * Each part has its own view (an AFudoDebugView), which is spawned when its variable is turned on and destroyed when it is turned off.
 * The views are updated after every frame in which the Fudo world stepped.
 *
 * Usage (in the console, or from code and Blueprints with SetShowTerrain, SetShowWater, SetShowWaterFlow and SetShowWind):
 * @code
 * Fudo.Debug.ShowWater 1
 * @endcode
 *
 * @warning This module is left out of shipping builds. A module that uses it has to depend on it only outside shipping
 *          (e.g. in Build.cs when Target.Configuration is not Shipping) and leave out its calls with #if !UE_BUILD_SHIPPING.
 */
UCLASS()
class FUDODEBUG_API UFudoDebugSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

  public:
    /**
     * Shows or hides the terrain as cubes in every world, by setting the console variable Fudo.Debug.ShowTerrain.
     * A value typed in the console takes priority, so this does nothing after the variable is set there.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Debug")
    static void SetShowTerrain(bool bShow);

    /** Shows or hides the water in every world with Fudo.Debug.ShowWater, in the same way as SetShowTerrain. */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Debug")
    static void SetShowWater(bool bShow);

    /** Shows or hides the flow of the water in every world with Fudo.Debug.ShowWaterFlow, in the same way as SetShowTerrain. */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Debug")
    static void SetShowWaterFlow(bool bShow);

    /** Shows or hides the wind in every world with Fudo.Debug.ShowWind, in the same way as SetShowTerrain. */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Debug")
    static void SetShowWind(bool bShow);

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

  protected:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

  private:
    void HandleStepped();

    /** Spawns the view if it should be shown and there is none, and destroys it if it should not be shown. */
    void ShowView(bool shouldShow, TSubclassOf<AFudoDebugView> viewClass, TObjectPtr<AFudoDebugView>& view);

  private:
    // The views while their console variables are on, or null

    UPROPERTY()
    TObjectPtr<AFudoDebugView> TerrainView;

    UPROPERTY()
    TObjectPtr<AFudoDebugView> WaterView;

    UPROPERTY()
    TObjectPtr<AFudoDebugView> WaterFlowView;

    UPROPERTY()
    TObjectPtr<AFudoDebugView> WindView;

    FDelegateHandle SteppedHandle;
};
