// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <utility>

#include "fudo/core/base/FunctionRef.h"

using fudo::core::FunctionRef;

namespace
{
int Call(FunctionRef<int(int)> fn, int value)
{
    return fn(value);
}

int Double(int value)
{
    return value * 2;
}
} // namespace

TEST_CASE("A FunctionRef calls the lambda it was made from, without copying it", "[core][function-ref]")
{
    // Changes its own state, and cannot be copied
    auto count = [calls = std::make_unique<int>(0)](int value) mutable { return *calls += value; };
    CHECK(Call(count, 1) == 1);
    CHECK(Call(count, 2) == 3);
    CHECK(count(0) == 3);
}

TEST_CASE("A FunctionRef takes a temporary, a const object and a function pointer", "[core][function-ref]")
{
    CHECK(Call([](int value) { return value + 1; }, 4) == 5);
    const auto subtract = [](int value) { return value - 1; };
    CHECK(Call(subtract, 4) == 3);
    CHECK(Call(&Double, 4) == 8);
    int (*volatile function)(int) = &Double;
    CHECK(Call(function, 4) == 8);
}

TEST_CASE("A const object is called as const", "[core][function-ref]")
{
    /** Tells which of its operators was called. */
    struct Overloaded
    {
        int operator()(int) { return 1; }
        int operator()(int) const { return 2; }
    };
    Overloaded object;
    CHECK(Call(object, 0) == 1);
    CHECK(Call(std::as_const(object), 0) == 2);
}

TEST_CASE("A FunctionRef passes references and move-only values on", "[core][function-ref]")
{
    int target = 0;
    const auto set = [](FunctionRef<void(int&, std::unique_ptr<int>)> fn, int& out) { fn(out, std::make_unique<int>(7)); };
    set([](int& out, std::unique_ptr<int> value) { out = *value; }, target);
    CHECK(target == 7);
}

TEST_CASE("A copy of a FunctionRef calls the same object", "[core][function-ref]")
{
    int sum = 0;
    const auto callThroughCopy = [](FunctionRef<void(int)> fn) {
        const FunctionRef<void(int)> copy = fn;
        fn(1);
        copy(2);
    };
    callThroughCopy([&sum](int value) { sum += value; });
    CHECK(sum == 3);
}
