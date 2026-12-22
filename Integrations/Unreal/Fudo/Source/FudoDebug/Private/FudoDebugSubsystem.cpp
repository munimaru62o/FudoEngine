// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoDebugSubsystem.h"

#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Views/FudoDebugTerrainView.h"
#include "Views/FudoDebugView.h"
#include "Views/FudoDebugWaterFlowView.h"
#include "Views/FudoDebugWaterView.h"
#include "Views/FudoDebugWindView.h"
#include "World/FudoWorldSubsystem.h"

namespace
{
// Braces with a trailing comma keep one argument per line.
// With parentheses, clang-format reads this as a function declaration and packs the arguments into two lines
TAutoConsoleVariable<bool> CVarShowTerrain{
    TEXT("Fudo.Debug.ShowTerrain"),
    false,
    TEXT("Shows the terrain of the Fudo world as cubes colored by material (1 to show, 0 to hide)."),
    ECVF_Cheat,
};

TAutoConsoleVariable<bool> CVarShowWater{
    TEXT("Fudo.Debug.ShowWater"),
    false,
    TEXT("Shows the water of the Fudo world as boxes colored by depth, orange where it is too thin to float on (1 to show, 0 to hide)."),
    ECVF_Cheat,
};

TAutoConsoleVariable<bool> CVarShowWaterFlow{
    TEXT("Fudo.Debug.ShowWaterFlow"),
    false,
    TEXT("Shows the flow of the water of the Fudo world as arrows that point where it goes, colored by speed (1 to show, 0 to hide)."),
    ECVF_Cheat,
};

TAutoConsoleVariable<bool> CVarShowWind{
    TEXT("Fudo.Debug.ShowWind"),
    false,
    TEXT("Shows the wind of the Fudo world as arrows that point where the air goes, colored by speed (1 to show, 0 to hide)."),
    ECVF_Cheat,
};
} // namespace

void UFudoDebugSubsystem::SetShowTerrain(bool bShow)
{
    CVarShowTerrain->Set(bShow, ECVF_SetByCode);
}

void UFudoDebugSubsystem::SetShowWater(bool bShow)
{
    CVarShowWater->Set(bShow, ECVF_SetByCode);
}

void UFudoDebugSubsystem::SetShowWaterFlow(bool bShow)
{
    CVarShowWaterFlow->Set(bShow, ECVF_SetByCode);
}

void UFudoDebugSubsystem::SetShowWind(bool bShow)
{
    CVarShowWind->Set(bShow, ECVF_SetByCode);
}

void UFudoDebugSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    // The Fudo world subsystem is initialized first, so its event can be subscribed to here
    UFudoWorldSubsystem* subsystem = Collection.InitializeDependency<UFudoWorldSubsystem>();
    if (subsystem != nullptr)
    {
        SteppedHandle = subsystem->OnStepped.AddUObject(this, &UFudoDebugSubsystem::HandleStepped);
    }
}

void UFudoDebugSubsystem::Deinitialize()
{
    if (UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>(); subsystem != nullptr)
    {
        subsystem->OnStepped.Remove(SteppedHandle);
    }
    ShowView(false, nullptr, TerrainView);
    ShowView(false, nullptr, WaterView);
    ShowView(false, nullptr, WaterFlowView);
    ShowView(false, nullptr, WindView);
    Super::Deinitialize();
}

void UFudoDebugSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    ShowView(CVarShowTerrain.GetValueOnGameThread(), AFudoDebugTerrainView::StaticClass(), TerrainView);
    ShowView(CVarShowWater.GetValueOnGameThread(), AFudoDebugWaterView::StaticClass(), WaterView);
    ShowView(CVarShowWaterFlow.GetValueOnGameThread(), AFudoDebugWaterFlowView::StaticClass(), WaterFlowView);
    ShowView(CVarShowWind.GetValueOnGameThread(), AFudoDebugWindView::StaticClass(), WindView);
}

TStatId UFudoDebugSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UFudoDebugSubsystem, STATGROUP_Tickables);
}

bool UFudoDebugSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UFudoDebugSubsystem::HandleStepped()
{
    const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    if (subsystem == nullptr)
    {
        return;
    }
    for (AFudoDebugView* view : { TerrainView.Get(), WaterView.Get(), WaterFlowView.Get(), WindView.Get() })
    {
        if (IsValid(view))
        {
            view->Update(*subsystem);
        }
    }
}

void UFudoDebugSubsystem::ShowView(bool shouldShow, TSubclassOf<AFudoDebugView> viewClass, TObjectPtr<AFudoDebugView>& view)
{
    if (!shouldShow)
    {
        // IsValid, since the view may already be destroyed (e.g. while the world ends)
        if (IsValid(view))
        {
            view->Destroy();
        }
        view = nullptr;
        return;
    }

    const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
    if (IsValid(view) || subsystem == nullptr || !subsystem->HasFudoWorld())
    {
        return;
    }
    FActorSpawnParameters parameters;
    parameters.ObjectFlags |= RF_Transient;
    view = GetWorld()->SpawnActor<AFudoDebugView>(viewClass, parameters);
    if (view != nullptr)
    {
        // The current state is drawn right away, not at the next step. After that, HandleStepped updates the view after each step
        view->Update(*subsystem);
    }
}
