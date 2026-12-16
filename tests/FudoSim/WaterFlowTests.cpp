// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>

#include "fudo/core/ColumnSpace.h"
#include "fudo/sim/water/Water.h"
#include "water/WaterFlow.h"

using Catch::Approx;
using fudo::core::ColumnSpace;
using fudo::sim::WaterDesc;
using fudo::sim::detail::ColumnFlows;
using fudo::sim::detail::FlowSettings;

namespace
{
constexpr WaterDesc Desc{ ColumnSpace{ 2.0, 2 }, 0.05, 1.5, 0.5 };
} // namespace

TEST_CASE("The flow settings follow from the description", "[sim][water-flow]")
{
    const FlowSettings settings = fudo::sim::detail::MakeFlowSettings(Desc);
    CHECK(settings.FlowPerLevel == Approx(fudo::sim::detail::Gravity * Desc.PipeDepth * Desc.StepSeconds));
    CHECK(settings.FlowKept == Approx(std::exp(-Desc.FlowDamping * Desc.StepSeconds)));
    CHECK(settings.DepthPerFlow == Approx(Desc.StepSeconds / (Desc.Space.CellSize * Desc.Space.CellSize)));
}

TEST_CASE("The level difference keeps small depths on high ground", "[sim][water-flow]")
{
    CHECK(fudo::sim::detail::GetLevelDifference(1.0f, 0.5f, 0.0f, 0.25f) == 1.25f);

    // Near 8192 a float has steps of about 0.001, so ground + depth could not hold these depths
    constexpr float HighGround = 8192.0f;
    CHECK(fudo::sim::detail::GetLevelDifference(HighGround, 0.0002f, HighGround, 0.0001f) == 0.0002f - 0.0001f);
}

TEST_CASE("A flow speeds up toward the lower level and slows down by damping", "[sim][water-flow]")
{
    const FlowSettings settings{ 2.0f, 0.5f, 1.0f };
    CHECK(fudo::sim::detail::UpdateFlow(0.0f, 3.0f, settings) == 6.0f);
    CHECK(fudo::sim::detail::UpdateFlow(0.0f, -3.0f, settings) == -6.0f);
    CHECK(fudo::sim::detail::UpdateFlow(4.0f, 0.0f, settings) == 2.0f);
}

TEST_CASE("Only the flows that leave a column count as its outflow", "[sim][water-flow]")
{
    // Along each axis, a positive flow enters from the column before and leaves to the next one
    CHECK(fudo::sim::detail::GetOutflow(ColumnFlows{ 1.0f, 2.0f, 4.0f, 8.0f }) == 12.0f);
    CHECK(fudo::sim::detail::GetOutflow(ColumnFlows{ -1.0f, -2.0f, -4.0f, -8.0f }) == 3.0f);
    CHECK(fudo::sim::detail::GetOutflow(ColumnFlows{}) == 0.0f);
}

TEST_CASE("The outflow is limited to the water of the column", "[sim][water-flow]")
{
    const FlowSettings settings{ 1.0f, 1.0f, 0.5f };
    CHECK(fudo::sim::detail::GetOutflowScale(1.0f, 1.0f, settings) == 1.0f);
    CHECK(fudo::sim::detail::GetOutflowScale(1.0f, 8.0f, settings) == 0.25f);
    CHECK(fudo::sim::detail::GetOutflowScale(0.0f, 8.0f, settings) == 0.0f);
    CHECK(fudo::sim::detail::GetOutflowScale(0.0f, 0.0f, settings) == 1.0f); // Not a division by 0

    // The column that the water comes from decides
    CHECK(fudo::sim::detail::LimitFlow(8.0f, 0.25f, 0.5f) == 2.0f);
    CHECK(fudo::sim::detail::LimitFlow(-8.0f, 0.25f, 0.5f) == -4.0f);
}

TEST_CASE("The flows on the sides change the depth, never below 0", "[sim][water-flow]")
{
    const FlowSettings settings{ 1.0f, 1.0f, 0.5f };
    CHECK(fudo::sim::detail::MoveDepth(1.0f, ColumnFlows{ 2.0f, 0.0f, 1.0f, 0.0f }, settings) == 1.5f);
    CHECK(fudo::sim::detail::MoveDepth(1.0f, ColumnFlows{ 0.0f, -1.0f, 0.0f, 1.0f }, settings) == 0.0f);
    CHECK(fudo::sim::detail::MoveDepth(1.0f, ColumnFlows{ 0.0f, 0.0f, 2.000001f, 0.0f }, settings) == 0.0f);
}

TEST_CASE("The limit of the step gets shorter with damping", "[sim][water-flow]")
{
    // With a 1 m column, courant = StepSeconds * sqrt(Gravity * PipeDepth), and the limit is sqrt((1 + kept) / 4).
    // A little less is allowed, because of StabilityMargin.
    const auto isStable = [](double courant, double damping) {
        const double stepSeconds = courant / std::sqrt(fudo::sim::detail::Gravity);
        return fudo::sim::detail::IsFlowStable(WaterDesc{ ColumnSpace{ 1.0, 2 }, stepSeconds, 1.0, damping });
    };
    CHECK(isStable(0.70, 0.0));
    CHECK_FALSE(isStable(std::sqrt(0.5) * 0.999, 0.0)); // Below the limit, but inside the margin
    CHECK_FALSE(isStable(0.71, 0.0));

    constexpr double StrongDamping = 1000.0; // Almost nothing is kept, so the limit is 0.5
    CHECK(isStable(0.49, StrongDamping));
    CHECK_FALSE(isStable(0.51, StrongDamping));
}
