// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "FudoDebugTerrainSubsystem.h"

#include "Engine/World.h"
#include "FudoDebugTerrainView.h"
#include "FudoWorldSubsystem.h"
#include "HAL/IConsoleManager.h"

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
} // namespace

void UFudoDebugTerrainSubsystem::SetShowTerrain(bool bShow)
{
    CVarShowTerrain->Set(bShow, ECVF_SetByCode);
}

void UFudoDebugTerrainSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    // The Fudo world subsystem is initialized first, so its event can be subscribed to here
    UFudoWorldSubsystem* subsystem = Collection.InitializeDependency<UFudoWorldSubsystem>();
    if (subsystem != nullptr)
    {
        SteppedHandle = subsystem->OnStepped.AddUObject(this, &UFudoDebugTerrainSubsystem::HandleStepped);
    }
}

void UFudoDebugTerrainSubsystem::Deinitialize()
{
    if (UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>(); subsystem != nullptr)
    {
        subsystem->OnStepped.Remove(SteppedHandle);
    }
    // The world may already be destroying its actors when it ends
    if (IsValid(View))
    {
        View->Destroy();
    }
    View = nullptr;
    Super::Deinitialize();
}

void UFudoDebugTerrainSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);

    const bool shouldShow = CVarShowTerrain.GetValueOnGameThread();
    if (shouldShow && View == nullptr)
    {
        const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>();
        if (subsystem == nullptr || !subsystem->HasFudoWorld())
        {
            return;
        }
        FActorSpawnParameters parameters;
        parameters.ObjectFlags |= RF_Transient;
        View = GetWorld()->SpawnActor<AFudoDebugTerrainView>(parameters);
        // Everything that changed before the view existed is drawn right away, not at the next step
        View->Update(*subsystem);
    }
    else if (!shouldShow && View != nullptr)
    {
        View->Destroy();
        View = nullptr;
    }
}

TStatId UFudoDebugTerrainSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UFudoDebugTerrainSubsystem, STATGROUP_Tickables);
}

bool UFudoDebugTerrainSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UFudoDebugTerrainSubsystem::HandleStepped()
{
    if (View == nullptr)
    {
        return;
    }
    if (const UFudoWorldSubsystem* subsystem = GetWorld()->GetSubsystem<UFudoWorldSubsystem>(); subsystem != nullptr)
    {
        View->Update(*subsystem);
    }
}
