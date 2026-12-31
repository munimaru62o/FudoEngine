// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "UObject/WeakObjectPtr.h"

#include <cstdint>

#include "fudo/core/base/Result.h"
#include "fudo/world/World.h"

/**
 * @class FFudoPlacements
 * @brief One kind of things placed in the Fudo world until they are removed (e.g. water sources, drains, wind forces):
 *        gives them Ids, and remembers who owns each one, so they are removed when their owner goes away.
 *
 * Usage (in a UObject that places them):
 * @code
 * // FudoWorld is null after the game world ended, which Place and Remove log
 * const int32 id = Sources.Place(TEXT("AddSource"), FudoWorld, Owner, Box, [&](fudo::world::World& world, uint32_t newId) {
 *     return world.Enqueue(fudo::water::SetWaterSourceCommand{ newId, ... });
 * });
 * Sources.Remove(TEXT("RemoveSource"), FudoWorld, id, removeFromWorld);
 * // After each step, while the game world has not ended:
 * Sources.RemoveGone(*FudoWorld, removeFromWorld);
 * @endcode
 */
class FFudoPlacements
{
  public:
    /**
     * Places something over Box, owned by Owner, by calling Enqueue with World and its Id, and returns the Id (1 or more).
     * Returns 0 and logs why (with Action, the name of the function that places it) if World is null (the Fudo world has ended),
     * Owner is null or being destroyed, Box is not valid, every Id has been given, or Enqueue fails.
     */
    int32 Place(const TCHAR* Action, fudo::world::World* World, const UObject* Owner, const FBox& Box,
        TFunctionRef<fudo::core::ValidationResult(fudo::world::World& world, uint32_t id)> Enqueue);

    /**
     * Removes a placement by calling RemoveFromWorld with World and its Id.
     * Returns false and logs why (with Action) if World is null (the Fudo world has ended), or Id is not one of these.
     */
    bool Remove(const TCHAR* Action, fudo::world::World* World, int32 Id, TFunctionRef<void(fudo::world::World& world, uint32_t id)> RemoveFromWorld);

    /** Removes every placement whose owner has been destroyed or is being destroyed, by calling RemoveFromWorld with World and the Id of each. */
    void RemoveGone(fudo::world::World& World, TFunctionRef<void(fudo::world::World& world, uint32_t id)> RemoveFromWorld);

  private:
    /** Whether an owner has been destroyed (or garbage collected), or is being destroyed (an actor or a component). */
    static bool IsGone(const TWeakObjectPtr<const UObject>& Owner);

  private:
    TMap<int32, TWeakObjectPtr<const UObject>> OwnersById;

    /** The last Id given. Ids are never given again, so a stale Id never removes a newer placement. */
    int32 LastId = 0;
};
