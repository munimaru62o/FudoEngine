// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

namespace fudo::core
{
/**
 * @struct Profiler
 * @brief Functions of the host that are told where the time of a step goes (e.g. into Unreal Insights or stat counters).
 *
 * The modules mark the parts of their steps with ProfileScope, and the host decides what to do with them.
 * Without functions (the default), nothing is told, and a ProfileScope costs only a check of a pointer.
 * The parts are steps of a module or of the world, not cells, so a step tells only a few dozen of them.
 *
 * Usage (the host):
 * @code
 * Profiler profiler;
 * profiler.BeginScope = [](void*, const char* name) { MyTrace::Begin(name); };
 * profiler.EndScope = [](void*) { MyTrace::End(); };
 * desc.Profiler = profiler;   // world::WorldDesc
 * @endcode
 *
 * @warning BeginScope and EndScope are called on the thread that runs the part, which may be another thread later.
 *          They must be thread-safe, and keep the scopes open on each thread apart (EndScope ends the last scope begun on its thread).
 */
struct Profiler
{
    /** Passed to the functions as it is, e.g. an object of the host. May be null. */
    void* Context = nullptr;

    /**
     * Called when a part begins.
     * The name is a string literal of the module (e.g. "Fudo Wind Advect"), so it lives for the whole program and can be a key.
     */
    void (*BeginScope)(void* context, const char* name) = nullptr;

    /** Called when the part that began last on this thread ends. */
    void (*EndScope)(void* context) = nullptr;
};

/**
 * @class ProfileScope
 * @brief Tells a profiler that a part begins when it is created, and that it ends when it is destroyed.
 *
 * Usage:
 * @code
 * void Wind::Advect()
 * {
 *     const core::ProfileScope scope(Profiler, "Fudo Wind Advect");
 *     ...
 * }
 * @endcode
 *
 * @note If the profiler has only one of its two functions, neither is called.
 */
class ProfileScope
{
  public:
    /** @param name A string literal (see Profiler::BeginScope). */
    ProfileScope(const Profiler& profiler, const char* name)
        : Context(profiler.Context)
        , EndScope(profiler.BeginScope != nullptr ? profiler.EndScope : nullptr)
    {
        if (EndScope != nullptr)
        {
            profiler.BeginScope(Context, name);
        }
    }

    // Neither copied nor moved, so the part ends exactly once, where the scope ends
    ProfileScope(const ProfileScope&) = delete;
    ProfileScope(ProfileScope&&) = delete;

    ~ProfileScope()
    {
        if (EndScope != nullptr)
        {
            EndScope(Context);
        }
    }

  public:
    ProfileScope& operator=(const ProfileScope&) = delete;
    ProfileScope& operator=(ProfileScope&&) = delete;

  private:
    // Copied from the profiler, so the scope does not depend on it staying where it is

    void* Context;

    /** Null if nothing is told. */
    void (*EndScope)(void* context);
};
} // namespace fudo::core
