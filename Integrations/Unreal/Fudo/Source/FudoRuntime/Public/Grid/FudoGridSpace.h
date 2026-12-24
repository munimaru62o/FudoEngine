// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "fudo/core/space/GridSpace.h"

#include "FudoGridSpace.generated.h"

/**
 * @struct FFudoGridSpace
 * @brief Which grid a cell belongs to: the size of the cells of one grid, for the functions of UFudoGridLibrary.
 *
 * Get it from the object of the grid (e.g. UFudoTerrain::GetSpace).
 * Blueprints can keep it in a variable and pass it on, but not change it, since only some sizes are valid.
 *
 * @note It is not saved with an asset or a level, so get it again after loading instead of relying on a saved value.
 */
USTRUCT(BlueprintType)
struct FUDORUNTIME_API FFudoGridSpace
{
    GENERATED_BODY()

    /** No grid (IsSet is false). */
    FFudoGridSpace() = default;

    /** @param space Must have passed fudo::core::Validate(). */
    explicit FFudoGridSpace(const fudo::core::GridSpace& space)
        : Space(space)
    {
    }

    friend bool operator==(const FFudoGridSpace&, const FFudoGridSpace&) = default;

    /** False if there was no grid to get it from (e.g. there is no Fudo world). */
    [[nodiscard]] bool IsSet() const { return Space.CellSize > 0.0; }

    /** The core's space, in meters. Not valid for the core's functions if IsSet is false. */
    [[nodiscard]] const fudo::core::GridSpace& GetSpace() const { return Space; }

  private:
    fudo::core::GridSpace Space;
};

// Makes Unreal compare the struct with its operator==. By default it compares only the UPROPERTY members, and there are none,
// so any two spaces would count as the same. Python then passes an empty space to a function instead of the one it was given,
// since it skips copying a value that is the same as the default, and Find of an array in a Blueprint finds a wrong space.
template <>
struct TStructOpsTypeTraits<FFudoGridSpace> : public TStructOpsTypeTraitsBase2<FFudoGridSpace>
{
    enum
    {
        WithIdenticalViaEquality = true,
    };
};
