// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include "fudo/core/base/BuildConfig.h"

TEST_CASE("FudoCore is built without exceptions and RTTI", "[core][build]")
{
    const fudo::core::BuildConfig config = fudo::core::GetBuildConfig();

    CHECK_FALSE(config.ExceptionsEnabled);
    CHECK_FALSE(config.RttiEnabled);
}

TEST_CASE("Test executables are built with exceptions", "[core][build]")
{
    // Catch2 and the tests keep exceptions enabled; only the core targets disable them.
    bool caught = false;
    try
    {
        throw 1;
    }
    catch (int)
    {
        caught = true;
    }
    CHECK(caught);
}
