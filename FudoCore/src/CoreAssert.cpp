// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/core/Assert.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace fudo::core
{
    namespace
    {
        void DefaultAssertHandler(const AssertInfo& info)
        {
            std::fprintf(stderr, "%s(%d): FUDO_ASSERT failed: %s%s%s\n",
                info.File, info.Line, info.Expression,
                info.Message != nullptr ? " : " : "",
                info.Message != nullptr ? info.Message : "");
            std::fflush(stderr);
            std::abort();
        }

        // Atomic so that a handler installed on one thread is seen by asserts on another
        std::atomic<AssertHandler> CurrentHandler{ &DefaultAssertHandler };
    }

    AssertHandler SetAssertHandler(AssertHandler handler)
    {
        return CurrentHandler.exchange(handler != nullptr ? handler : &DefaultAssertHandler);
    }

    AssertHandler GetAssertHandler()
    {
        return CurrentHandler.load();
    }

    namespace detail
    {
        void ReportAssertFailure(const char* expression, const char* message, const char* file, int line)
        {
            const AssertInfo info{ expression, message, file, line };
            CurrentHandler.load()(info);
        }
    }
}
