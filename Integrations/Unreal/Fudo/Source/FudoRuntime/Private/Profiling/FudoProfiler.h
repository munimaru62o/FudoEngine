// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "fudo/core/base/Profiler.h"

/**
 * Tells the parts of the steps of the Fudo world to Unreal: as cycle stats in "stat Fudo", and as CPU events in Unreal Insights.
 *
 * - "stat Fudo" in the console lists how long each part takes per frame, and how many times it ran.
 * - In Unreal Insights, the parts are in the timeline of the game thread, with their names (e.g. "Fudo Wind Pressure").
 *   Start the game with -trace=cpu (or enable the CPU channel in the Trace menu of the editor).
 *
 * Both are left out of builds without stats and trace (e.g. shipping), and the profiler is empty there.
 */
namespace FudoProfiler
{
/** The profiler for fudo::world::WorldDesc, and for the parts that the plugin does after the steps. Its functions are thread-safe, and it needs no context. */
fudo::core::Profiler Get();
} // namespace FudoProfiler
