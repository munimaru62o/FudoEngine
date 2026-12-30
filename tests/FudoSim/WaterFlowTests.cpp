// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>

#include "Support/Gravity.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/sim/water/WaterDesc.h"
#include "water/WaterFlow.h"

using Catch::Approx;
using fudo::core::ColumnSpace;
using fudo::sim::WaterDesc;
using fudo::sim::WaterVelocity;
using fudo::sim::water::ColumnFlows;
using fudo::sim::water::FlowSettings;
using fudo::tests::EarthGravity;

namespace
{
constexpr WaterDesc Desc{ ColumnSpace{ 2.0, 2 }, 0.05, 1.5, 0.5, 0.013 };
} // namespace

TEST_CASE("The flow settings follow from the description", "[sim][water-flow]")
{
    const FlowSettings settings = fudo::sim::water::MakeFlowSettings(Desc, EarthGravity);
    CHECK(settings.FlowPerLevel == Approx(EarthGravity * Desc.PipeDepth * Desc.StepSeconds));
    CHECK(settings.FlowKept == Approx(std::exp(-Desc.FlowDamping * Desc.StepSeconds)));
    CHECK(settings.DepthPerFlow == Approx(Desc.StepSeconds / (Desc.Space.CellSize * Desc.Space.CellSize)));
    CHECK(settings.Friction == Approx(Desc.PipeDepth * Desc.StepSeconds * Desc.BottomFriction / Desc.Space.CellSize));
}

TEST_CASE("The level difference keeps small depths on high ground", "[sim][water-flow]")
{
    CHECK(fudo::sim::water::GetLevelDifference(1.0f, 0.5f, 0.0f, 0.25f) == 1.25f);

    // Near 8192 a float has steps of about 0.001, so ground + depth could not hold these depths
    constexpr float HighGround = 8192.0f;
    CHECK(fudo::sim::water::GetLevelDifference(HighGround, 0.0002f, HighGround, 0.0001f) == 0.0002f - 0.0001f);
}

TEST_CASE("A flow speeds up toward the lower level and slows down by damping", "[sim][water-flow]")
{
    const FlowSettings settings{ 2.0f, 0.5f, 1.0f };
    CHECK(fudo::sim::water::UpdateFlow(0.0f, 3.0f, settings) == 6.0f);
    CHECK(fudo::sim::water::UpdateFlow(0.0f, -3.0f, settings) == -6.0f);
    CHECK(fudo::sim::water::UpdateFlow(4.0f, 0.0f, settings) == 2.0f);
}

TEST_CASE("Water passes between two columns from the higher ground up to the higher level", "[sim][water-flow]")
{
    using fudo::sim::water::GetPassedDepth;
    CHECK(GetPassedDepth(0.0f, 3.0f, 0.0f, 1.0f) == 3.0f);
    CHECK(GetPassedDepth(0.0f, 3.0f, 2.0f, 0.5f) == 1.0f);
    CHECK(GetPassedDepth(2.0f, 0.5f, 0.0f, 3.0f) == 1.0f); // The same from the other side
    CHECK(GetPassedDepth(0.0f, 1.0f, 2.0f, 0.5f) == 0.5f);
    CHECK(GetPassedDepth(0.0f, 1.0f, 2.0f, 0.0f) <= 0.0f); // A dry step that the water does not reach

    // As in the test of the level difference
    constexpr float HighGround = 8192.0f;
    CHECK(GetPassedDepth(HighGround, 0.0002f, HighGround - 1.0f, 0.0001f) == 0.0002f);
}

TEST_CASE("Friction weakens a flow, more in shallow water, and never turns it around", "[sim][water-flow]")
{
    using fudo::sim::water::GetFlowAfterFriction;
    constexpr float Friction = 0.5f;
    const float flow = GENERATE(6.0f, -6.0f);
    const float depth = GENERATE(0.01f, 0.5f, 2.0f);
    CAPTURE(flow, depth);
    const float after = GetFlowAfterFriction(flow, depth, Friction);
    CHECK(after / flow > 0.0f);
    CHECK(after / flow < 1.0f);
    CHECK(std::abs(after) < std::abs(GetFlowAfterFriction(flow, 2.0f * depth, Friction)));
    // The friction is the one of the flow that is left
    CHECK(after + Friction / (depth * depth * depth) * after * std::abs(after) == Approx(flow));

    CHECK(GetFlowAfterFriction(flow, depth, 0.0f) == flow);
}

TEST_CASE("Friction leaves the right flow for the largest settings that are allowed", "[sim][water-flow]")
{
    // Thin water that falls down a very high step
    constexpr float HighGround = 1.0e6f;
    constexpr float Depth = 0.001f;
    constexpr WaterDesc LargeDesc{ ColumnSpace{ 1048576.0, 2 }, 2.0, 5.0e9, 0.0, 1.0e8 };
    REQUIRE(Validate(LargeDesc, EarthGravity).IsSuccess());
    const FlowSettings settings = fudo::sim::water::MakeFlowSettings(LargeDesc, EarthGravity);
    const float flow = fudo::sim::water::UpdateFlow(0.0f, fudo::sim::water::GetLevelDifference(HighGround, Depth, 0.0f, 0.0f), settings);
    const float passedDepth = fudo::sim::water::GetPassedDepth(HighGround, Depth, 0.0f, 0.0f);

    // Almost all of the flow is lost, so friction / passedDepth^3 * after^2 is about the flow before
    const double expected = std::sqrt(static_cast<double>(flow) * std::pow(static_cast<double>(passedDepth), 3.0) / settings.Friction);
    CHECK(fudo::sim::water::GetFlowAfterFriction(flow, passedDepth, settings.Friction) == Approx(expected));
}

TEST_CASE("Friction stops a flow that has no water to pass through", "[sim][water-flow]")
{
    using fudo::sim::water::GetFlowAfterFriction;
    // The cube of the last one is too small for a float
    const float depth = GENERATE(-1.0f, 0.0f, 1.0e-20f);
    CAPTURE(depth);
    CHECK(GetFlowAfterFriction(6.0f, depth, 0.5f) == 0.0f);
    CHECK(GetFlowAfterFriction(0.0f, depth, 0.5f) == 0.0f);
}

TEST_CASE("Only the flows that leave a column count as its outflow", "[sim][water-flow]")
{
    // Along each axis, a positive flow enters from the column before and leaves to the next one
    CHECK(fudo::sim::water::GetOutflow(ColumnFlows{ 1.0f, 2.0f, 4.0f, 8.0f }) == 12.0f);
    CHECK(fudo::sim::water::GetOutflow(ColumnFlows{ -1.0f, -2.0f, -4.0f, -8.0f }) == 3.0f);
    CHECK(fudo::sim::water::GetOutflow(ColumnFlows{}) == 0.0f);
}

TEST_CASE("The outflow is limited to the water of the column", "[sim][water-flow]")
{
    const FlowSettings settings{ 1.0f, 1.0f, 0.5f };
    CHECK(fudo::sim::water::GetOutflowScale(1.0f, 1.0f, settings) == 1.0f);
    CHECK(fudo::sim::water::GetOutflowScale(1.0f, 8.0f, settings) == 0.25f);
    CHECK(fudo::sim::water::GetOutflowScale(0.0f, 8.0f, settings) == 0.0f);
    CHECK(fudo::sim::water::GetOutflowScale(0.0f, 0.0f, settings) == 1.0f); // Not a division by 0

    // The column that the water comes from decides
    CHECK(fudo::sim::water::LimitFlow(8.0f, 0.25f, 0.5f) == 2.0f);
    CHECK(fudo::sim::water::LimitFlow(-8.0f, 0.25f, 0.5f) == -4.0f);
}

TEST_CASE("The flows on the sides change the depth, never below 0", "[sim][water-flow]")
{
    const FlowSettings settings{ 1.0f, 1.0f, 0.5f };
    CHECK(fudo::sim::water::MoveDepth(1.0f, ColumnFlows{ 2.0f, 0.0f, 1.0f, 0.0f }, settings) == 1.5f);
    CHECK(fudo::sim::water::MoveDepth(1.0f, ColumnFlows{ 0.0f, -1.0f, 0.0f, 1.0f }, settings) == 0.0f);
    CHECK(fudo::sim::water::MoveDepth(1.0f, ColumnFlows{ 0.0f, 0.0f, 2.000001f, 0.0f }, settings) == 0.0f);
}

TEST_CASE("The velocity is the average flow through the water of the column", "[sim][water-flow]")
{
    // Flows of 2 and 4 m^3/s along X through 0.5 m of water in a 2 m column: 3 / (0.5 * 2) = 3 m/s
    const WaterVelocity velocity = fudo::sim::water::GetVelocity(ColumnFlows{ 2.0f, -1.0f, 4.0f, -3.0f }, 0.5f, 2.0f);
    CHECK(velocity.X == 3.0f);
    CHECK(velocity.Y == -2.0f);

    // A nearly dry column has none, instead of a huge speed
    const float shallow = fudo::sim::MinWaterVelocityDepth * 0.5f;
    const WaterVelocity dry = fudo::sim::water::GetVelocity(ColumnFlows{ 1.0f, 1.0f, 1.0f, 1.0f }, shallow, 1.0f);
    CHECK(dry.X == 0.0f);
    CHECK(dry.Y == 0.0f);
}

TEST_CASE("The limit of the step gets shorter with damping", "[sim][water-flow]")
{
    // With a 1 m column, courant = StepSeconds * sqrt(gravity * PipeDepth), and the limit is sqrt((1 + kept) / 4).
    // A little less is allowed, because of StabilityMargin.
    const auto isStable = [](double courant, double damping) {
        const double stepSeconds = courant / std::sqrt(EarthGravity);
        return fudo::sim::water::IsFlowStable(WaterDesc{ ColumnSpace{ 1.0, 2 }, stepSeconds, 1.0, damping }, EarthGravity);
    };
    CHECK(isStable(0.70, 0.0));
    CHECK_FALSE(isStable(std::sqrt(0.5) * 0.999, 0.0)); // Below the limit, but inside the margin
    CHECK_FALSE(isStable(0.71, 0.0));

    constexpr double StrongDamping = 1000.0; // Almost nothing is kept, so the limit is 0.5
    CHECK(isStable(0.49, StrongDamping));
    CHECK_FALSE(isStable(0.51, StrongDamping));
}
