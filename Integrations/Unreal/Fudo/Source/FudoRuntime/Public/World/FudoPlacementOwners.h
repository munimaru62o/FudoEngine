// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

#include <concepts>
#include <functional>

/**
 * @class FFudoPlacementOwners
 * @brief Gives Ids to things placed in the Fudo world until they are removed (e.g. water sources, drains, wind forces),
 *        and remembers who owns each one, so they are removed when their owner goes away.
 *
 * Usage (in a UObject that places them):
 * @code
 * const int32 id = SourceOwners.Add(TEXT("AddSource"), Owner, Box);
 * if (id != 0 && FudoWorld->Enqueue(fudo::sim::SetWaterSourceCommand{ static_cast<uint32_t>(id), ... }).HasError()) { SourceOwners.Remove(id); }
 * // After each step:
 * SourceOwners.RemoveGone([&](int32 goneId) { FudoWorld->Enqueue(fudo::sim::RemoveWaterSourceCommand{ static_cast<uint32_t>(goneId) }); });
 * @endcode
 */
class FFudoPlacementOwners
{
  public:
    /**
     * Remembers a new placement owned by Owner, over Box, and returns its Id (1 or more).
     * Returns 0 and logs why (with Action, the name of the function that places it)
     * if Owner is null or being destroyed, Box is not valid, or every Id has been given.
     */
    int32 Add(const TCHAR* Action, const UObject* Owner, const FBox& Box);

    /** Forgets a placement. Returns false if Id is not one of these. */
    bool Remove(int32 Id);

    /**
     * Forgets every placement whose owner has been destroyed or is being destroyed, and calls fn(id) for each,
     * e.g. to remove it from the Fudo world.
     */
    template <class Fn>
        requires std::invocable<Fn&, int32>
    void RemoveGone(Fn&& fn)
    {
        for (auto it = OwnersById.CreateIterator(); it; ++it)
        {
            if (IsGone(it.Value()))
            {
                std::invoke(fn, it.Key());
                it.RemoveCurrent();
            }
        }
    }

  private:
    /** Whether an owner has been destroyed (or garbage collected), or is being destroyed (an actor or a component). */
    static bool IsGone(const TWeakObjectPtr<const UObject>& Owner);

  private:
    TMap<int32, TWeakObjectPtr<const UObject>> OwnersById;

    /** The last Id given. Ids are never given again, so a stale Id never removes a newer placement. */
    int32 LastId = 0;
};
