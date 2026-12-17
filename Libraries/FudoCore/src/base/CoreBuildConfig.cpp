// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/core/base/BuildConfig.h"

namespace fudo::core
{
namespace
{
// MSVC defines _CPPUNWIND with /EHsc and _CPPRTTI with /GR.
// Clang / GCC define __cpp_exceptions and __cpp_rtti.
#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
constexpr bool ExceptionsEnabled = true;
#else
constexpr bool ExceptionsEnabled = false;
#endif

#if defined(__cpp_rtti) || defined(_CPPRTTI)
constexpr bool RttiEnabled = true;
#else
constexpr bool RttiEnabled = false;
#endif
} // namespace

BuildConfig GetBuildConfig()
{
    return BuildConfig{ ExceptionsEnabled, RttiEnabled };
}
} // namespace fudo::core
