// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/Api.h"

/**
 * @def FUDO_ENABLE_ASSERTS
 * @brief Selects whether FUDO_ASSERT checks are compiled in (1) or not (0).
 *
 * By default they are enabled unless NDEBUG is defined.
 * A host defines it for the whole build to override the default (e.g. FUDO_ENABLE_ASSERTS=1 to keep the checks in an optimized build).
 *
 * @warning It must have the same value in every translation unit of a program (the core and the host),
 *          because inline functions and templates in the core headers use FUDO_ASSERT.
 */
#ifndef FUDO_ENABLE_ASSERTS
    #ifdef NDEBUG
        #define FUDO_ENABLE_ASSERTS 0
    #else
        #define FUDO_ENABLE_ASSERTS 1
    #endif
#endif

namespace fudo::core
{
/**
 * @struct AssertInfo
 * @brief Details of a failed FUDO_ASSERT.
 *
 * All strings have static storage duration.
 */
struct AssertInfo
{
    /** The condition as written in the source. */
    const char* Expression;

    /** FUDO_ASSERT_MSG's message, or nullptr. */
    const char* Message;

    const char* File;
    int Line;
};

/**
 * Called when a FUDO_ASSERT fails.
 * A host (the UE adapter, a test executable, ...) replaces it to connect the core to its own error reporting.
 *
 * @warning A handler for real use should not return (log, then break into the debugger or stop the program).
 *          If it returns, execution continues after the FUDO_ASSERT;
 *          only test spies that merely record the failure should do that.
 */
using AssertHandler = void (*)(const AssertInfo& info);

/**
 * Installs a handler and returns the previous one.
 * nullptr restores the default handler, which writes the failure to stderr and calls std::abort().
 */
FUDO_CORE_API AssertHandler SetAssertHandler(AssertHandler handler);

FUDO_CORE_API AssertHandler GetAssertHandler();

namespace detail
{
/** Called by the FUDO_ASSERT macros. Not for direct use. */
FUDO_CORE_API void ReportAssertFailure(const char* expression, const char* message, const char* file, int line);
} // namespace detail
} // namespace fudo::core

#if FUDO_ENABLE_ASSERTS
    /**
     * @def FUDO_ASSERT
     * @brief Checks for a bug in the code (a broken invariant).
     *
     * Not for failures the caller is expected to handle: those are returned as Result / ValidationResult.
     * A failure calls the AssertHandler (see SetAssertHandler).
     *
     * @note The condition is not evaluated when FUDO_ENABLE_ASSERTS is 0.
     */
    #define FUDO_ASSERT(cond) \
        do \
        { \
            if (!(cond)) [[unlikely]] \
            { \
                ::fudo::core::detail::ReportAssertFailure(#cond, nullptr, __FILE__, __LINE__); \
            } \
        } while (false)

    /** FUDO_ASSERT with a message, which must be a string literal. */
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
// clang-format off
    #define FUDO_ASSERT(cond)          do { (void)sizeof(!(cond)); } while (false)
    #define FUDO_ASSERT_MSG(cond, msg) do { (void)sizeof(!(cond)); } while (false)
// clang-format on
#endif
