// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "fudo/core/base/Profiler.h"

namespace fudo::tests
{
/**
 * @class ProfilerSpy
 * @brief Records the parts that a core::Profiler is told about, in order.
 *
 * A part that begins is recorded as "+Name", and one that ends as "-Name", with the name of the last part still open.
 *
 * Usage:
 * @code
 * ProfilerSpy spy;
 * desc.Profiler = spy.GetProfiler();
 * ...
 * CHECK(spy.GetEvents() == std::vector<std::string>{ "+Fudo World Step", "-Fudo World Step" });
 * @endcode
 *
 * @warning GetProfiler points to the spy, so the spy must outlive what uses the profiler. Not thread-safe.
 */
class ProfilerSpy
{
  public:
    ProfilerSpy() = default;

    // Not copied or moved, since the profiler points to it
    ProfilerSpy(const ProfilerSpy&) = delete;
    ProfilerSpy(ProfilerSpy&&) = delete;

  public:
    ProfilerSpy& operator=(const ProfilerSpy&) = delete;
    ProfilerSpy& operator=(ProfilerSpy&&) = delete;

  public:
    [[nodiscard]] core::Profiler GetProfiler()
    {
        core::Profiler profiler;
        profiler.Context = this;
        profiler.BeginScope = &Begin;
        profiler.EndScope = &End;
        return profiler;
    }

    [[nodiscard]] const std::vector<std::string>& GetEvents() const { return Events; }

    /** The parts begun and not ended yet. */
    [[nodiscard]] std::size_t GetOpenCount() const { return OpenNames.size(); }

    /** An EndScope without an open part, which is a bug of the caller. */
    [[nodiscard]] int GetUnmatchedEndCount() const { return UnmatchedEndCount; }

    void Clear() { Events.clear(); }

  private:
    static void Begin(void* context, const char* name)
    {
        ProfilerSpy& spy = *static_cast<ProfilerSpy*>(context);
        spy.OpenNames.emplace_back(name);
        spy.Events.push_back("+" + spy.OpenNames.back());
    }

    static void End(void* context)
    {
        ProfilerSpy& spy = *static_cast<ProfilerSpy*>(context);
        if (spy.OpenNames.empty())
        {
            ++spy.UnmatchedEndCount;
            return;
        }
        spy.Events.push_back("-" + spy.OpenNames.back());
        spy.OpenNames.pop_back();
    }

  private:
    std::vector<std::string> Events;
    std::vector<std::string> OpenNames;
    int UnmatchedEndCount = 0;
};
} // namespace fudo::tests
