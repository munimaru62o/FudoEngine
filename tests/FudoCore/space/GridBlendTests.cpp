// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <limits>

#include "fudo/core/space/GridBlend.h"

using Catch::Approx;
using fudo::core::AxisBlend;
using fudo::core::BlendCorners;
using fudo::core::GetAxisBlend;
using fudo::core::GetCornerWeights;

namespace
{
constexpr double CellSize = 2.0;
constexpr double CenterOffset = 0.5;
constexpr double LastSideOffset = 1.0;
} // namespace

TEST_CASE("GetAxisBlend gives the cells whose centers are around a position", "[core][grid-blend]")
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

TEST_CASE("GetAxisBlend gives the cells whose sides toward + are around a position", "[core][grid-blend]")
{
    // The sides toward + of cells -1 and 0 are at 0 m and 2 m
    const AxisBlend atSide = GetAxisBlend(0.0, CellSize, LastSideOffset);
    CHECK(atSide.First == -1);
    CHECK(atSide.Fraction == 0.0);

    const AxisBlend between = GetAxisBlend(0.5, CellSize, LastSideOffset);
    CHECK(between.First == -1);
    CHECK(between.Fraction == 0.25);
}

TEST_CASE("GetAxisBlend reaches one cell outside int32_t at the ends of the range", "[core][grid-blend]")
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

TEST_CASE("GetCornerWeights gives each value more weight the nearer it is", "[core][grid-blend]")
{
    CHECK(GetCornerWeights(0.0f, 0.0f) == std::array<float, 4>{ 1.0f, 0.0f, 0.0f, 0.0f });
    CHECK(GetCornerWeights(1.0f, 0.0f) == std::array<float, 4>{ 0.0f, 1.0f, 0.0f, 0.0f });
    CHECK(GetCornerWeights(0.0f, 1.0f) == std::array<float, 4>{ 0.0f, 0.0f, 1.0f, 0.0f });
    CHECK(GetCornerWeights(1.0f, 1.0f) == std::array<float, 4>{ 0.0f, 0.0f, 0.0f, 1.0f });
    CHECK(GetCornerWeights(0.25f, 0.5f) == std::array<float, 4>{ 0.375f, 0.125f, 0.375f, 0.125f });
}

TEST_CASE("BlendCorners gives the corner values at the corners and blends them between", "[core][grid-blend]")
{
    const std::array<float, 8> corners{ 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f };
    CHECK(BlendCorners(corners, 0.0f, 0.0f, 0.0f) == 1.0f);
    CHECK(BlendCorners(corners, 1.0f, 0.0f, 0.0f) == 2.0f);
    CHECK(BlendCorners(corners, 0.0f, 1.0f, 0.0f) == 3.0f);
    CHECK(BlendCorners(corners, 0.0f, 0.0f, 1.0f) == 5.0f);
    CHECK(BlendCorners(corners, 1.0f, 1.0f, 1.0f) == 8.0f);
    CHECK(BlendCorners(corners, 0.5f, 0.5f, 0.5f) == Approx(4.5f));
}

TEST_CASE("BlendCorners keeps a value that changes linearly along each axis", "[core][grid-blend]")
{
    // value = 1 + 2x + 3y + 4z at the corners
    const std::array<float, 8> corners{ 1.0f, 3.0f, 4.0f, 6.0f, 5.0f, 7.0f, 8.0f, 10.0f };
    CHECK(BlendCorners(corners, 0.25f, 0.5f, 0.75f) == Approx(1.0f + 2.0f * 0.25f + 3.0f * 0.5f + 4.0f * 0.75f));
}
