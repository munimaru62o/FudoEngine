// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <type_traits>

#include "fudo/wind/Wind.h"
#include "fudo/wind/WindCommand.h"
#include "fudo/wind/WindDesc.h"
#include "fudo/wind/WindObstacle.h"
#include "fudo/wind/WindVelocity.h"

// Compiles the FudoWind headers with the core settings (see tests/CMakeLists.txt).

namespace fudo::wind
{
namespace
{
// Commands and velocities are plain data
static_assert(std::is_trivially_copyable_v<SetAmbientWindCommand>);
static_assert(std::is_trivially_copyable_v<WindVelocity>);

static_assert(std::is_nothrow_move_constructible_v<Wind>);
static_assert(std::is_nothrow_move_assignable_v<Wind>);
static_assert(!std::is_copy_constructible_v<Wind>);
static_assert(!std::is_copy_assignable_v<Wind>);
} // namespace
} // namespace fudo::wind
