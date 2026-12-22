// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoPlacements.h"

#include "Components/ActorComponent.h"
#include "FudoLog.h"
#include "GameFramework/Actor.h"

int32 FFudoPlacements::Place(const TCHAR* Action, fudo::world::World* World, const UObject* Owner, const FBox& Box,
    TFunctionRef<fudo::core::ValidationResult(fudo::world::World& world, uint32_t id)> Enqueue)
{
    if (World == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the Fudo world has ended"), Action);
        return 0;
    }
    if (Owner == nullptr || IsGone(Owner))
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the owner is null or being destroyed"), Action);
        return 0;
    }
    if (!Box.IsValid)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the box is not valid"), Action);
        return 0;
    }
    if (LastId == MAX_int32)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: every Id has been given"), Action);
        return 0;
    }
    ++LastId;
    if (const fudo::core::ValidationResult result = Enqueue(*World, static_cast<uint32_t>(LastId)); result.HasError())
    {
        LogFudoError(Action, result.GetError());
        return 0;
    }
    OwnersById.Add(LastId, Owner);
    return LastId;
}

bool FFudoPlacements::Remove(
    const TCHAR* Action, fudo::world::World* World, int32 Id, TFunctionRef<void(fudo::world::World& world, uint32_t id)> RemoveFromWorld)
{
    if (World == nullptr)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: the Fudo world has ended"), Action);
        return false;
    }
    if (OwnersById.Remove(Id) == 0)
    {
        UE_LOG(LogFudo, Warning, TEXT("%s: nothing with the Id %d is placed"), Action, Id);
        return false;
    }
    RemoveFromWorld(*World, static_cast<uint32_t>(Id));
    return true;
}

void FFudoPlacements::RemoveGone(fudo::world::World& World, TFunctionRef<void(fudo::world::World& world, uint32_t id)> RemoveFromWorld)
{
    for (auto it = OwnersById.CreateIterator(); it; ++it)
    {
        if (IsGone(it.Value()))
        {
            RemoveFromWorld(World, static_cast<uint32_t>(it.Key()));
            it.RemoveCurrent();
        }
    }
}

bool FFudoPlacements::IsGone(const TWeakObjectPtr<const UObject>& Owner)
{
    // Null once the owner is destroyed, even before it is garbage collected
    const UObject* owner = Owner.Get();
    if (owner == nullptr)
    {
        return true;
    }
    if (const AActor* actor = Cast<AActor>(owner); actor != nullptr)
    {
        return actor->IsActorBeingDestroyed();
    }
    if (const UActorComponent* component = Cast<UActorComponent>(owner); component != nullptr)
    {
        return component->IsBeingDestroyed();
    }
    return false;
}
