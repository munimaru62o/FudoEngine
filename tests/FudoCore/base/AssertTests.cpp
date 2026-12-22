// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <string_view>

#include "Fakes/AssertSpy.h"
#include "fudo/core/base/Assert.h"

using fudo::core::AssertHandler;
using fudo::core::GetAssertHandler;
using fudo::core::SetAssertHandler;
using fudo::tests::ScopedAssertSpy;

namespace
{
void DummyHandler(const fudo::core::AssertInfo&)
{
}
} // namespace

TEST_CASE("SetAssertHandler returns the previous handler and nullptr restores the default", "[core][assert]")
{
    const AssertHandler defaultHandler = GetAssertHandler();
    REQUIRE(defaultHandler != nullptr);

    CHECK(SetAssertHandler(&DummyHandler) == defaultHandler);
    CHECK(GetAssertHandler() == &DummyHandler);

    CHECK(SetAssertHandler(nullptr) == &DummyHandler);
    CHECK(GetAssertHandler() == defaultHandler);
}

TEST_CASE("ScopedAssertSpy restores the previous handler", "[core][assert]")
{
    const AssertHandler before = GetAssertHandler();
    {
        const ScopedAssertSpy spy;
        CHECK(GetAssertHandler() != before);
    }
    CHECK(GetAssertHandler() == before);
}

#if FUDO_ENABLE_ASSERTS

TEST_CASE("A failing FUDO_ASSERT calls the handler with the failure details", "[core][assert]")
{
    const ScopedAssertSpy spy;
    const int two = 2;

    const int line = __LINE__ + 1;
    FUDO_ASSERT(two + two == 5);

    REQUIRE(spy.GetFailureCount() == 1);
    const fudo::core::AssertInfo& info = spy.GetLastFailure();
    CHECK(std::string_view(info.Expression) == "two + two == 5");
    CHECK(info.Message == nullptr);
    CHECK(std::string_view(info.File).ends_with("AssertTests.cpp"));
    CHECK(info.Line == line);
}

TEST_CASE("FUDO_ASSERT_MSG passes its message to the handler", "[core][assert]")
{
    const ScopedAssertSpy spy;
    const bool loaded = false;

    FUDO_ASSERT_MSG(loaded, "the chunk is not loaded");

    REQUIRE(spy.GetFailureCount() == 1);
    CHECK(std::string_view(spy.GetLastFailure().Expression) == "loaded");
    CHECK(std::string_view(spy.GetLastFailure().Message) == "the chunk is not loaded");
}

TEST_CASE("A passing FUDO_ASSERT does not call the handler", "[core][assert]")
{
    const ScopedAssertSpy spy;
    const int two = 2;

    FUDO_ASSERT(two + two == 4);
    FUDO_ASSERT_MSG(two > 0, "positive");

    CHECK(spy.GetFailureCount() == 0);
}

#else

TEST_CASE("A disabled FUDO_ASSERT does not evaluate its condition", "[core][assert]")
{
    const ScopedAssertSpy spy;
    int evaluated = 0;

    FUDO_ASSERT(++evaluated == 100);
    FUDO_ASSERT_MSG(++evaluated == 100, "never evaluated");

    CHECK(evaluated == 0);
    CHECK(spy.GetFailureCount() == 0);
}

#endif
