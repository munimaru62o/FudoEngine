// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"

#include "FudoDebugTerrainSubsystem.generated.h"

class AFudoDebugTerrainView;
class UFudoWorldSubsystem;

/**
 * @class UFudoDebugTerrainSubsystem
 * @brief Shows the terrain of the Fudo world as cubes while the console variable Fudo.Debug.ShowTerrain is 1.
 *
 * Spawns an AFudoDebugTerrainView when the variable is turned on, and destroys it when it is turned off.
 * The view is updated after every frame in which the Fudo world stepped.
 *
 * Usage (in the console, or from code and Blueprints with SetShowTerrain):
 * @code
 * Fudo.Debug.ShowTerrain 1
 * @endcode
 *
 * @warning This module is left out of shipping builds. A module that uses it has to depend on it only outside shipping
 *          (e.g. in Build.cs when Target.Configuration is not Shipping) and leave out its calls with #if !UE_BUILD_SHIPPING.
 */
UCLASS()
class FUDODEBUG_API UFudoDebugTerrainSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

  public:
    /**
     * Shows or hides the terrain as cubes in every world, by setting the console variable Fudo.Debug.ShowTerrain.
     * A value typed in the console takes priority, so this does nothing after the variable is set there.
     */
    UFUNCTION(BlueprintCallable, Category = "Fudo|Debug")
    static void SetShowTerrain(bool bShow);

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;

  protected:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

  private:
    void HandleStepped();

    /** Spawns the view and draws the current terrain with it. Leaves View null if the spawn fails. */
    void CreateView(const UFudoWorldSubsystem& subsystem);

    /** Destroys the view if there is one. */
    void DestroyView();

  private:
    /** The view while the console variable is on, or null. */
    UPROPERTY()
    TObjectPtr<AFudoDebugTerrainView> View;

    FDelegateHandle SteppedHandle;
};
