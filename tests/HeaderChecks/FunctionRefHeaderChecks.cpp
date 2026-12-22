// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <type_traits>

#include "fudo/core/base/FunctionRef.h"

// Compiles FunctionRef with the core settings (see tests/CMakeLists.txt)

namespace fudo::core
{
namespace
{
using Callback = FunctionRef<int(const int&)>;

// Passed by value like a pointer
static_assert(std::is_trivially_copyable_v<Callback>);
static_assert(!std::is_default_constructible_v<Callback>);

// Only what can be called with the arguments, and gives the result
static_assert(std::is_convertible_v<int (*)(int), Callback>);
static_assert(!std::is_constructible_v<Callback, int (*)(int&)>); // The argument is const
static_assert(!std::is_constructible_v<Callback, int (*)(int, int)>);
static_assert(!std::is_constructible_v<Callback, void (*)(int)>);
static_assert(std::is_convertible_v<int (*)(int), FunctionRef<void(int)>>); // The result is not used

int CallTwice(Callback fn)
{
    return fn(1) + fn(2);
}

[[maybe_unused]] int UseFunctionRef()
{
    int sum = 0;
    return CallTwice([&sum](int value) { return sum += value; });
}
} // namespace
} // namespace fudo::core
