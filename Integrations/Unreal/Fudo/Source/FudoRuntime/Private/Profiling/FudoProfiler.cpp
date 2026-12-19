// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Profiling/FudoProfiler.h"

#include "Misc/ScopeLock.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Stats/DynamicStats.h"
#include "Stats/Stats.h"

DECLARE_STATS_GROUP(TEXT("Fudo"), STATGROUP_Fudo, STATCAT_Advanced);

namespace
{
#if STATS || CPUPROFILERTRACE_ENABLED

/** A part that began on this thread and has not ended. */
struct FOpenScope
{
    #if STATS
    FCycleCounter Counter;
    #endif
    /** Whether the begin of the part went to Unreal Insights, so its end goes there too. */
    bool bTraced = false;
};

/** The parts open on each thread, the last one at the end. The core ends the parts of a thread in the opposite order. */
thread_local TArray<FOpenScope, TInlineAllocator<16>> OpenScopes;

    #if STATS
/**
 * The stat of a part, made the first time the part begins.
 * The names are string literals of the core, so their addresses are the keys.
 */
TStatId FindStatId(const char* name)
{
    static FCriticalSection lock;
    static TMap<const char*, TStatId> statIds;
    const FScopeLock scopeLock(&lock);
    if (const TStatId* statId = statIds.Find(name); statId != nullptr)
    {
        return *statId;
    }
    // Making a stat is slow, so it is done once per part
    const TStatId statId = FDynamicStats::CreateStatId<FStatGroup_STATGROUP_Fudo>(FString(UTF8_TO_TCHAR(name)));
    statIds.Add(name, statId);
    return statId;
}
    #endif

void BeginScope(void* /*context*/, const char* name)
{
    FOpenScope& scope = OpenScopes.AddDefaulted_GetRef();
    #if CPUPROFILERTRACE_ENABLED
    if (UE_TRACE_CHANNELEXPR_IS_ENABLED(CpuChannel))
    {
        FCpuProfilerTrace::OutputBeginDynamicEvent(name);
        scope.bTraced = true;
    }
    #endif
    #if STATS
    scope.Counter.Start(FindStatId(name));
    #endif
}

void EndScope(void* /*context*/)
{
    // The core always ends a part it began, so this is a bug of the core
    if (!ensureMsgf(!OpenScopes.IsEmpty(), TEXT("A part of the Fudo world ended without beginning")))
    {
        return;
    }
    FOpenScope& scope = OpenScopes.Last();
    #if STATS
    scope.Counter.Stop();
    #endif
    #if CPUPROFILERTRACE_ENABLED
    if (scope.bTraced)
    {
        FCpuProfilerTrace::OutputEndEvent();
    }
    #endif
    OpenScopes.Pop(EAllowShrinking::No);
}

#endif
} // namespace

fudo::core::Profiler FudoProfiler::Get()
{
    fudo::core::Profiler profiler;
#if STATS || CPUPROFILERTRACE_ENABLED
    profiler.BeginScope = &BeginScope;
    profiler.EndScope = &EndScope;
#endif
    return profiler;
}
