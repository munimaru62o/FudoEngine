// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>

#include "fudo/core/space/GridAxis.h"

using fudo::core::AxisBlend;
using fudo::core::GetAxisBlend;

namespace
{
constexpr double CellSize = 2.0;
constexpr double CenterOffset = 0.5;
constexpr double LastSideOffset = 1.0;
} // namespace

TEST_CASE("GetAxisBlend gives the cells whose centers are around a position", "[core][grid-axis]")
{
    // The centers of cells 0 and 1 are at 1 m and 3 m
    const AxisBlend atCenter = GetAxisBlend(1.0, CellSize, CenterOffset);
    CHECK(atCenter.First == 0);
    CHECK(atCenter.Fraction == 0.0);

    const AxisBlend between = GetAxisBlend(2.5, CellSize, CenterOffset);
    CHECK(between.First == 0);
    CHECK(between.Fraction == 0.75);

    // Before the center of its own cell, a position is between that cell and the one before
    const AxisBlend beforeCenter = GetAxisBlend(0.5, CellSize, CenterOffset);
    CHECK(beforeCenter.First == -1);
    CHECK(beforeCenter.Fraction == 0.75);
}

TEST_CASE("GetAxisBlend gives the cells whose sides toward + are around a position", "[core][grid-axis]")
{
    // The sides toward + of cells -1 and 0 are at 0 m and 2 m
    const AxisBlend atSide = GetAxisBlend(0.0, CellSize, LastSideOffset);
    CHECK(atSide.First == -1);
    CHECK(atSide.Fraction == 0.0);

    const AxisBlend between = GetAxisBlend(0.5, CellSize, LastSideOffset);
    CHECK(between.First == -1);
    CHECK(between.Fraction == 0.25);
}

TEST_CASE("GetAxisBlend reaches one cell outside int32_t at the ends of the range", "[core][grid-axis]")
{
    constexpr int64_t MinCell = std::numeric_limits<int32_t>::min();
    constexpr int64_t MaxCell = std::numeric_limits<int32_t>::max();

    // The start of the first cell, before its center
    const AxisBlend first = GetAxisBlend(static_cast<double>(MinCell) * CellSize, CellSize, CenterOffset);
    CHECK(first.First == MinCell - 1);
    CHECK(first.Fraction == 0.5);

    // In the last cell, past its center
    const AxisBlend last = GetAxisBlend((static_cast<double>(MaxCell) + 0.75) * CellSize, CellSize, CenterOffset);
    CHECK(last.First == MaxCell);
    CHECK(last.Fraction == 0.25);
}
