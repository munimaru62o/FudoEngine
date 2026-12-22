// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "Fakes/ProfilerSpy.h"
#include "fudo/core/base/Profiler.h"

using fudo::core::Profiler;
using fudo::core::ProfileScope;
using fudo::tests::ProfilerSpy;

TEST_CASE("A ProfileScope tells the profiler that a part begins and ends, nested parts too", "[core][profiler]")
{
    ProfilerSpy spy;
    const Profiler profiler = spy.GetProfiler();
    {
        const ProfileScope outer(profiler, "Outer");
        {
            const ProfileScope inner(profiler, "Inner");
        }
    }
    CHECK(spy.GetEvents() == std::vector<std::string>{ "+Outer", "+Inner", "-Inner", "-Outer" });
    CHECK(spy.GetOpenCount() == 0);
    CHECK(spy.GetUnmatchedEndCount() == 0);
}

TEST_CASE("A ProfileScope tells nothing to a profiler without both functions", "[core][profiler]")
{
    ProfilerSpy spy;
    Profiler profiler = spy.GetProfiler();
    SECTION("No functions")
    {
        profiler = Profiler{};
    }
    SECTION("No BeginScope")
    {
        profiler.BeginScope = nullptr;
    }
    SECTION("No EndScope")
    {
        profiler.EndScope = nullptr;
    }
    {
        const ProfileScope scope(profiler, "Part");
    }
    CHECK(spy.GetEvents().empty());
}
