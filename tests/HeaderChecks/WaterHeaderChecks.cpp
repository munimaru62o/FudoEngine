// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <type_traits>

#include "fudo/sim/water/Water.h"
#include "fudo/sim/water/WaterCommand.h"
#include "fudo/sim/water/WaterLayer.h"

// Compiles the FudoSim headers with the core settings (see tests/CMakeLists.txt).

namespace fudo::sim
{
namespace
{
// Commands are plain data
static_assert(std::is_trivially_copyable_v<AddWaterCommand>);
static_assert(std::is_trivially_copyable_v<WaterVelocity>);
static_assert(std::is_trivially_copyable_v<WaterSurface>);
static_assert(std::is_trivially_copyable_v<LowerWaterLayer>);
static_assert(std::is_trivially_copyable_v<WaterLayer>);

static_assert(std::is_nothrow_move_constructible_v<Water>);
static_assert(std::is_nothrow_move_assignable_v<Water>);
static_assert(!std::is_copy_constructible_v<Water>);
static_assert(!std::is_copy_assignable_v<Water>);
} // namespace
} // namespace fudo::sim
