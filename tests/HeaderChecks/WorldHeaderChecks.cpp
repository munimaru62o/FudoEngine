// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <type_traits>
#include <utility>

#include "fudo/sim/water/Water.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/world/World.h"

// Compiles World.h with the core settings (see tests/CMakeLists.txt).
// WorldMain.cpp compiles it too; this file adds the checks on the type itself.

namespace fudo::world
{
namespace
{
// Move-only, with noexcept moves so a world can be stored in a Result
static_assert(std::is_nothrow_move_constructible_v<World>);
static_assert(std::is_nothrow_move_assignable_v<World>);
static_assert(!std::is_copy_constructible_v<World>);
static_assert(!std::is_copy_assignable_v<World>);

// The host reads the modules but edits only through the world
static_assert(std::is_same_v<decltype(std::declval<World&>().GetTerrain()), const terrain::Terrain*>);
static_assert(std::is_same_v<decltype(std::declval<World&>().GetWater()), const sim::Water*>);
} // namespace
} // namespace fudo::world
