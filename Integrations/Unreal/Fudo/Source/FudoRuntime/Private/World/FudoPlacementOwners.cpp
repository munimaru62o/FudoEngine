// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoPlacementOwners.h"

#include "Components/ActorComponent.h"
#include "FudoLog.h"
#include "GameFramework/Actor.h"

int32 FFudoPlacementOwners::Add(const TCHAR* Action, const UObject* Owner, const FBox& Box)
{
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
    OwnersById.Add(LastId, Owner);
    return LastId;
}

bool FFudoPlacementOwners::Remove(int32 Id)
{
    return OwnersById.Remove(Id) > 0;
}

bool FFudoPlacementOwners::IsGone(const TWeakObjectPtr<const UObject>& Owner)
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
