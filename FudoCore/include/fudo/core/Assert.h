// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/Api.h"

// FUDO_ASSERT: checks for bugs in the code (broken invariants), 
// not for failures the caller is expected to handle (those are returned as Result / ValidationResult).
//
// FUDO_ENABLE_ASSERTS selects whether the checks are compiled in. By default they are enabled unless NDEBUG is defined.
// It must have the same value in every translation unit of a program (the core and the host),
// because inline functions and templates in the core headers use FUDO_ASSERT.
// A host defines it for the whole build to override the default (e.g. FUDO_ENABLE_ASSERTS=1 to keep the checks in an optimized build).
#ifndef FUDO_ENABLE_ASSERTS
    #ifdef NDEBUG
        #define FUDO_ENABLE_ASSERTS 0
    #else
        #define FUDO_ENABLE_ASSERTS 1
    #endif
#endif

namespace fudo::core
{
    // Details of a failed FUDO_ASSERT. All strings have static storage duration.
    struct AssertInfo
    {
        const char* Expression;   // The condition as written in the source
        const char* Message;      // FUDO_ASSERT_MSG's message, or nullptr
        const char* File;
        int         Line;
    };

    // Called when a FUDO_ASSERT fails.
    // A host (the UE adapter, a test executable, ...) replaces it to connect the core to its own error reporting.
    // A handler for real use should not return (log, then break into the debugger or stop the program).
    // If it returns, execution continues after the FUDO_ASSERT; only test spies that merely record the failure should do that.
    using AssertHandler = void (*)(const AssertInfo& info);

    // Installs a handler and returns the previous one. nullptr restores the default handler,
    // which writes the failure to stderr and calls std::abort().
    FUDO_CORE_API AssertHandler SetAssertHandler(AssertHandler handler);
    FUDO_CORE_API AssertHandler GetAssertHandler();

    namespace detail
    {
        // Called by the macros below. Not for direct use.
        FUDO_CORE_API void ReportAssertFailure(const char* expression, const char* message, const char* file, int line);
    }
}

#if FUDO_ENABLE_ASSERTS
    #define FUDO_ASSERT(cond) \
        do \
        { \
            if (!(cond)) [[unlikely]] \
            { \
                ::fudo::core::detail::ReportAssertFailure(#cond, nullptr, __FILE__, __LINE__); \
            } \
        } while (false)

    // msg must be a string literal
    #define FUDO_ASSERT_MSG(cond, msg) \
        do \
        { \
            if (!(cond)) [[unlikely]] \
            { \
                ::fudo::core::detail::ReportAssertFailure(#cond, msg, __FILE__, __LINE__); \
            } \
        } while (false)
#else
    // The condition is not evaluated, but still has to compile, and the variables it uses
    // do not become "unused".
    #define FUDO_ASSERT(cond)          do { (void)sizeof(!(cond)); } while (false)
    #define FUDO_ASSERT_MSG(cond, msg) do { (void)sizeof(!(cond)); } while (false)
#endif
