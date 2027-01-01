// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "fudo/core/base/Sort.h"

TEST_CASE("SortAndRemoveRepeated sorts the values and keeps each once", "[core][sort]")
{
    std::vector<int> values{ 3, 1, 3, 2, 1 };
    fudo::core::SortAndRemoveRepeated(values);
    CHECK(values == std::vector<int>{ 1, 2, 3 });

    std::vector<int> none;
    fudo::core::SortAndRemoveRepeated(none);
    CHECK(none.empty());
}
