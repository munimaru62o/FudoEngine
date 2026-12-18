// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>

#include "wind/WindMath.h"

using Catch::Approx;
using fudo::sim::wind::BlendCorners;
using fudo::sim::wind::GetDivergence;
using fudo::sim::wind::GetOpenShare;
using fudo::sim::wind::IsAmbientFace;
using fudo::sim::wind::IsInflowFace;
using fudo::sim::wind::RelaxPressure;

TEST_CASE("BlendCorners gives the corner values at the corners and blends them between", "[sim][wind]")
{
    const std::array<float, 8> corners{ 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f };
    CHECK(BlendCorners(corners, 0.0f, 0.0f, 0.0f) == 1.0f);
    CHECK(BlendCorners(corners, 1.0f, 0.0f, 0.0f) == 2.0f);
    CHECK(BlendCorners(corners, 0.0f, 1.0f, 0.0f) == 3.0f);
    CHECK(BlendCorners(corners, 0.0f, 0.0f, 1.0f) == 5.0f);
    CHECK(BlendCorners(corners, 1.0f, 1.0f, 1.0f) == 8.0f);
    CHECK(BlendCorners(corners, 0.5f, 0.5f, 0.5f) == Approx(4.5f));
}

TEST_CASE("BlendCorners keeps a value that changes linearly along each axis", "[sim][wind]")
{
    // value = 1 + 2x + 3y + 4z at the corners
    const std::array<float, 8> corners{ 1.0f, 3.0f, 4.0f, 6.0f, 5.0f, 7.0f, 8.0f, 10.0f };
    CHECK(BlendCorners(corners, 0.25f, 0.5f, 0.75f) == Approx(1.0f + 2.0f * 0.25f + 3.0f * 0.5f + 4.0f * 0.75f));
}

TEST_CASE("GetDivergence is how much more flows out of a cell than in", "[sim][wind]")
{
    constexpr float CellSize = 2.0f;
    CHECK(GetDivergence({ 3.0f, -1.0f, 2.0f }, { 3.0f, -1.0f, 2.0f }, CellSize) == 0.0f);
    CHECK(GetDivergence({ 3.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, CellSize) == Approx(1.0f));
    CHECK(GetDivergence({ 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 3.0f }, CellSize) == Approx(-1.0f));
}

TEST_CASE("GetOpenShare is what the fuller of the two cells leaves open", "[sim][wind]")
{
    CHECK(GetOpenShare(0.0f, 0.0f) == 1.0f);
    CHECK(GetOpenShare(0.25f, 0.75f) == Approx(0.25f));
    CHECK(GetOpenShare(0.75f, 0.25f) == Approx(0.25f));
    CHECK(GetOpenShare(1.0f, 0.0f) == 0.0f);
}

TEST_CASE("RelaxPressure gives the pressure that makes the divergence 0 if the neighbors stay", "[sim][wind]")
{
    constexpr float CellSize = 0.5f;
    constexpr float OpenNeighborPressureSum = 3.0f;
    constexpr float Divergence = 2.0f;
    // Six open faces, some faces holding their velocity, and partly open faces
    const float openShareSum = GENERATE(6.0f, 3.0f, 0.75f);
    const float pressure = RelaxPressure(OpenNeighborPressureSum, openShareSum, Divergence, CellSize);
    // Subtracting the differences of the pressures from the velocities on those faces, weighted by how open they are,
    // removes this much divergence
    const float removedDivergence = (OpenNeighborPressureSum - openShareSum * pressure) / (CellSize * CellSize);
    CHECK(removedDivergence == Approx(Divergence));
}

TEST_CASE("IsInflowFace is true where the ambient wind blows from the edge into the interior", "[sim][wind]")
{
    // The edge toward - of the interior
    CHECK(IsInflowFace(false, true, 1.0f));
    CHECK_FALSE(IsInflowFace(false, true, -1.0f));
    // The edge toward + of the interior
    CHECK(IsInflowFace(true, false, -1.0f));
    CHECK_FALSE(IsInflowFace(true, false, 1.0f));
    // No wind along the axis, or not between the edge and the interior
    CHECK_FALSE(IsInflowFace(false, true, 0.0f));
    CHECK_FALSE(IsInflowFace(true, true, 1.0f));
    CHECK_FALSE(IsInflowFace(false, false, 1.0f));
}

TEST_CASE("IsAmbientFace is true between edge cells and on inflow faces", "[sim][wind]")
{
    CHECK(IsAmbientFace(false, false, 0.0f));
    CHECK(IsAmbientFace(false, true, 1.0f));
    CHECK_FALSE(IsAmbientFace(false, true, -1.0f));
    CHECK_FALSE(IsAmbientFace(true, true, 1.0f));
}
