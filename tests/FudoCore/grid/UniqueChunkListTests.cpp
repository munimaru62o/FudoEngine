// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <type_traits>
#include <vector>

#include "fudo/core/grid/UniqueChunkList.h"
#include "fudo/core/space/Coord.h"

using fudo::core::ChunkCoord;
using fudo::core::ColumnChunkCoord;
using fudo::core::UniqueChunkList;

// Stored in classes that are returned in a Result
static_assert(std::is_nothrow_move_constructible_v<UniqueChunkList<>>);
static_assert(std::is_nothrow_move_assignable_v<UniqueChunkList<>>);

TEMPLATE_TEST_CASE("A UniqueChunkList keeps each chunk once, in the order they were first added", "[core][grid]", ChunkCoord, ColumnChunkCoord)
{
    UniqueChunkList<TestType> list;
    CHECK(list.GetChunks().empty());

    const TestType far{ 5, -3 };
    const TestType origin{ 0, 0 };
    const TestType swapped{ -3, 5 };
    for (const TestType& chunk : { far, origin, far, swapped, origin })
    {
        list.Add(chunk);
    }
    CHECK(std::ranges::equal(list.GetChunks(), std::vector{ far, origin, swapped }));
}

TEST_CASE("A chunk can be added again after Clear", "[core][grid]")
{
    UniqueChunkList<> list;
    list.Add(ChunkCoord{ 1, 2, 3 });
    list.Add(ChunkCoord{ 4, 5, 6 });
    list.Clear();
    CHECK(list.GetChunks().empty());

    list.Add(ChunkCoord{ 4, 5, 6 });
    CHECK(std::ranges::equal(list.GetChunks(), std::vector{ ChunkCoord{ 4, 5, 6 } }));
}
