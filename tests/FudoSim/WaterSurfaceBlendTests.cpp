// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

#include "fudo/sim/water/Water.h"
#include "water/WaterSurfaceBlend.h"

using Catch::Approx;
using fudo::sim::FullyWetDepth;
using fudo::sim::WaterSurface;
using fudo::sim::WaterVelocity;
using fudo::sim::water::BlendColumns;
using fudo::sim::water::ColumnWater;

namespace
{
using Columns = std::array<const ColumnWater*, 4>;

WaterSurface Blend(const Columns& columns, float fractionX, float fractionY)
{
    const std::optional<WaterSurface> surface = BlendColumns(columns, fractionX, fractionY);
    REQUIRE(surface.has_value());
    return *surface;
}
} // namespace

TEST_CASE("The water between wet columns is blended by how near their centers are", "[sim][water-surface]")
{
    const ColumnWater a{ 0.0f, 1.0f, WaterVelocity{ 1.0f, 0.0f } };
    const ColumnWater b{ 0.0f, 2.0f, WaterVelocity{ 2.0f, 0.0f } };
    const ColumnWater c{ 1.0f, 3.0f, WaterVelocity{ 0.0f, 3.0f } };
    const ColumnWater d{ 1.0f, 4.0f, WaterVelocity{ 0.0f, 4.0f } };
    const Columns columns{ &a, &b, &c, &d };

    SECTION("At the center of a column, its own water")
    {
        const WaterSurface atB = Blend(columns, 1.0f, 0.0f);
        CHECK(atB.Level == Approx(2.0f));
        CHECK(atB.Depth == Approx(2.0f));
        CHECK(atB.Velocity.X == Approx(2.0f));
        CHECK(atB.Velocity.Y == Approx(0.0f));
    }
    SECTION("Between the centers, the average")
    {
        const WaterSurface middle = Blend(columns, 0.5f, 0.5f);
        CHECK(middle.Level == Approx((1.0f + 2.0f + 4.0f + 5.0f) / 4.0f));
        CHECK(middle.Depth == Approx((1.0f + 2.0f + 3.0f + 4.0f) / 4.0f));
        CHECK(middle.Velocity.X == Approx(0.75f));
        CHECK(middle.Velocity.Y == Approx(1.75f));
    }
}

TEST_CASE("The level stays flat toward a dry column, while the depth falls", "[sim][water-surface]")
{
    // Water 1 m deep next to a dry cliff 5 m high
    const ColumnWater water{ 0.0f, 1.0f, WaterVelocity{} };
    const ColumnWater cliff{ 5.0f, 0.0f, WaterVelocity{} };
    const Columns columns{ &water, &cliff, &water, &cliff };

    const WaterSurface middle = Blend(columns, 0.5f, 0.5f);
    CHECK(middle.Level == Approx(1.0f));
    CHECK(middle.Depth == Approx(0.5f));

    // Nearer the cliff the wet columns have less than WetLevelShare of the weights, so the level starts to rise toward it
    const WaterSurface nearCliff = Blend(columns, 0.9f, 0.5f);
    CHECK(nearCliff.Level > 1.0f);
    CHECK(nearCliff.Level < 5.0f);
}

TEST_CASE("Without wet columns the level is the blend of the ground", "[sim][water-surface]")
{
    const ColumnWater low{ 0.0f, 0.0f, WaterVelocity{} };
    const ColumnWater high{ 2.0f, 0.0f, WaterVelocity{} };
    const WaterSurface middle = Blend(Columns{ &low, &high, &low, &high }, 0.5f, 0.5f);
    CHECK(middle.Level == Approx(1.0f));
    CHECK(middle.Depth == 0.0f);
}

TEST_CASE("The level does not jump as the last wet column dries", "[sim][water-surface]")
{
    const ColumnWater high{ 2.0f, 0.0f, WaterVelocity{} };
    const ColumnWater wet{ 0.0f, FullyWetDepth, WaterVelocity{} };
    float lastLevel = Blend(Columns{ &wet, &high, &high, &high }, 0.5f, 0.5f).Level;
    constexpr int32_t StepCount = 1000;
    for (int32_t i = 0; i <= StepCount; ++i)
    {
        // From fully wet to dry, in small steps
        const float depth = FullyWetDepth * static_cast<float>(StepCount - i) / StepCount;
        const ColumnWater drying{ 0.0f, depth, WaterVelocity{} };
        const float level = Blend(Columns{ &drying, &high, &high, &high }, 0.5f, 0.5f).Level;
        CAPTURE(depth);
        // Much less than the difference of the grounds (2 m) in each step
        CHECK(std::abs(level - lastLevel) < 0.01f);
        lastLevel = level;
    }
    // Dry, it is the blend of the ground
    CHECK(lastLevel == Approx(1.5f));
}

TEST_CASE("A missing column is left out of the blend", "[sim][water-surface]")
{
    const ColumnWater a{ 0.0f, 1.0f, WaterVelocity{ 1.0f, 0.0f } };
    const ColumnWater b{ 0.0f, 3.0f, WaterVelocity{ 3.0f, 0.0f } };

    // Only the columns along X exist, so the position along Y does not matter
    const WaterSurface surface = Blend(Columns{ &a, &b, nullptr, nullptr }, 0.5f, 0.8f);
    CHECK(surface.Depth == Approx(2.0f));
    CHECK(surface.Level == Approx(2.0f));
    CHECK(surface.Velocity.X == Approx(2.0f));

    CHECK_FALSE(BlendColumns(Columns{ nullptr, nullptr, nullptr, nullptr }, 0.5f, 0.5f).has_value());
}
