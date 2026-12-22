// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/base/Assert.h"

namespace fudo::tests
{
/**
 * @class ScopedAssertSpy
 * @brief Installs an assert handler that only records failures, for the lifetime of the object.
 *
 * The previous handler is restored when the object is destroyed.
 *
 * Usage:
 * @code
 * ScopedAssertSpy spy;
 * FUDO_ASSERT(false);
 * CHECK(spy.GetFailureCount() == 1);
 * @endcode
 *
 * @warning The handler returns, so execution continues after the failed FUDO_ASSERT.
 *          Use it only where continuing is harmless (e.g. calling FUDO_ASSERT directly in a test).
 * @warning Do not make it throw: the core is built without exceptions,
 *          and an exception passing through core functions is undefined behavior.
 */
class ScopedAssertSpy
{
  private:
    static inline int FailureCount = 0;
    static inline core::AssertInfo LastFailure{};

  public:
    ScopedAssertSpy()
        : Previous(core::SetAssertHandler(&Record))
    {
        FailureCount = 0;
        LastFailure = {};
    }

    ~ScopedAssertSpy() { core::SetAssertHandler(Previous); }

    ScopedAssertSpy(const ScopedAssertSpy&) = delete;

  public:
    ScopedAssertSpy& operator=(const ScopedAssertSpy&) = delete;

  public:
    int GetFailureCount() const { return FailureCount; }
    const core::AssertInfo& GetLastFailure() const { return LastFailure; }

  private:
    static void Record(const core::AssertInfo& info)
    {
        ++FailureCount;
        LastFailure = info;
    }

  private:
    core::AssertHandler Previous;
};
} // namespace fudo::tests
