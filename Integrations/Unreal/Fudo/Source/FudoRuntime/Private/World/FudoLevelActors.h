// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "EngineUtils.h"
#include "FudoLog.h"

/**
 * The only actor of a type in a level, for the types that a level can have one of (e.g. AFudoWaterArea).
 * Returns null if there is none, or if there is more than one (logged as an error).
 */
template <class ActorType>
const ActorType* FindOnlyActor(UWorld& level)
{
    const ActorType* found = nullptr;
    for (TActorIterator<ActorType> it(&level); it; ++it)
    {
        if (found != nullptr)
        {
            UE_LOG(LogFudo,
                Error,
                TEXT("The level has more than one %s (%s and %s), so none of them is used"),
                *ActorType::StaticClass()->GetName(),
                *found->GetName(),
                *it->GetName());
            return nullptr;
        }
        found = *it;
    }
    return found;
}
