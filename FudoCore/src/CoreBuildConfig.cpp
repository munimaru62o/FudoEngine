// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/core/BuildConfig.h"

namespace fudo::core
{
    namespace
    {
        // MSVC defines _CPPUNWIND with /EHsc and _CPPRTTI with /GR.
        // Clang / GCC define __cpp_exceptions and __cpp_rtti.
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
        constexpr bool kExceptionsEnabled = true;
#else
        constexpr bool kExceptionsEnabled = false;
#endif

#if defined(__cpp_rtti) || defined(_CPPRTTI)
        constexpr bool kRttiEnabled = true;
#else
        constexpr bool kRttiEnabled = false;
#endif
    }

    BuildConfig GetBuildConfig()
    {
        return BuildConfig{ kExceptionsEnabled, kRttiEnabled };
    }
}
