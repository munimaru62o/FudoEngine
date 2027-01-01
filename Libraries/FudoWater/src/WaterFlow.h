// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/WaterDesc.h"
#include "fudo/water/WaterVelocity.h"

namespace fudo::water
{
// The calculations of the virtual pipe method for one column or one side between two columns.
// They only use their arguments. TopWater and LowerWater apply them to their columns and pipes.
// gravity is the acceleration of gravity (m/s^2), as Water::Create was given it.

// --- The settings of a step ---
// The range of the factors of FlowSettings. Like the limits of the input (e.g. MaxWaterGroundHeight),
// it is far beyond any real use, and keeps the products of the factors and the other values far below the largest float.

inline constexpr double MinFlowFactor = 1.0e-12;
inline constexpr double MaxFlowFactor = 1.0e12;

/**
 * The part of the limit of the step that IsFlowStable allows.
 * The rest is room for the rounding errors of the float calculation, which are far smaller.
 */
inline constexpr double StabilityMargin = 0.99;

/**
 * @struct FlowSettings
 * @brief The factors of one step, calculated from a WaterDesc once at each step instead of for every pipe.
 */
struct FlowSettings
{
    /** How much flow one step adds for each meter of level difference (m^3/s per m). */
    float FlowPerLevel = 0.0f;

    /** The part of a flow that is left after one step of damping (0 to 1). */
    float FlowKept = 0.0f;

    /** How much one step of a flow changes the depth of a column (m per m^3/s). */
    float DepthPerFlow = 0.0f;

    /** How strongly one step of friction slows a flow through a whole pipe (s). 0 for none. See GetFlowAfterFriction. */
    float Friction = 0.0f;

    /** Water with only flows below this comes to rest (m^3/s, through one pipe). 0 for never. See WaterDesc::RestFlow. */
    float RestFlow = 0.0f;
};

// The factors of FlowSettings, in double so that they can be checked before they become float

[[nodiscard]] inline double GetFlowPerLevel(const WaterDesc& desc, double gravity)
{
    // A pipe is as wide as a column and PipeDepth deep, and as long as the distance between two columns.
    // So gravity * (width * depth) / length * time is gravity * depth * time.
    return gravity * desc.PipeDepth * desc.StepSeconds;
}

[[nodiscard]] inline double GetFlowKept(const WaterDesc& desc)
{
    return std::exp(-desc.FlowDamping * desc.StepSeconds);
}

[[nodiscard]] inline double GetDepthPerFlow(const WaterDesc& desc)
{
    return desc.StepSeconds / core::GetCellArea(desc.Space);
}

[[nodiscard]] inline double GetFriction(const WaterDesc& desc)
{
    return desc.PipeDepth * desc.StepSeconds * desc.BottomFriction / desc.Space.CellSize;
}

[[nodiscard]] inline double GetRestFlow(const WaterDesc& desc)
{
    return desc.RestFlow * desc.Space.CellSize;
}

/**
 * Whether the factors are from MinFlowFactor to MaxFlowFactor.
 * FlowKept is not checked, since it is always from 0 to 1, and 0 only means that no flow is kept.
 */
[[nodiscard]] inline bool AreFactorsInRange(const WaterDesc& desc, double gravity)
{
    // False for NaN too
    const auto isInRange = [](double factor) { return factor >= MinFlowFactor && factor <= MaxFlowFactor; };
    // It may be below MinFlowFactor, since 0 only means that there is no friction
    const bool isFrictionInRange = GetFriction(desc) <= MaxFlowFactor;
    // In the same way, 0 only means that no water rests
    const bool isRestFlowInRange = GetRestFlow(desc) <= MaxFlowFactor;
    const bool isFlowPerLevelInRange = isInRange(GetFlowPerLevel(desc, gravity));
    const bool isDepthPerFlowInRange = isInRange(GetDepthPerFlow(desc));
    return isFrictionInRange && isRestFlowInRange && isFlowPerLevelInRange && isDepthPerFlowInRange;
}

/** @param desc Must have passed Validate() with gravity, which checks the range of the factors. */
[[nodiscard]] inline FlowSettings MakeFlowSettings(const WaterDesc& desc, double gravity)
{
    return FlowSettings{
        static_cast<float>(GetFlowPerLevel(desc, gravity)),
        static_cast<float>(GetFlowKept(desc)),
        static_cast<float>(GetDepthPerFlow(desc)),
        static_cast<float>(GetFriction(desc)),
        static_cast<float>(GetRestFlow(desc)),
    };
}

/**
 * Whether waves do not grow from step to step with these settings.
 *
 * The wave that grows first is the shortest one, where every column is the opposite of its neighbors (like a chessboard).
 * One step changes its height x to x' = (1 + kept - s) * x - kept * xBefore, with s = 8 * courant^2.
 * The factor 8 is the 4 neighbors times 2, since a neighbor is as far below the average as the column is above it.
 * It does not grow while s < 2 * (1 + kept), so courant^2 has to be below (1 + kept) / 4.
 * Friction is left out: it only weakens the flows, so it does not make waves grow.
 */
[[nodiscard]] inline bool IsFlowStable(const WaterDesc& desc, double gravity)
{
    // How many columns a wave crosses in one step
    const double courant = std::sqrt(gravity * desc.PipeDepth) * desc.StepSeconds / desc.Space.CellSize;
    return courant * courant < StabilityMargin * (1.0 + GetFlowKept(desc)) / 4.0;
}

// --- One pipe, from column A to column B ---
/** How much higher the water level of column A is than that of column B (m). */
[[nodiscard]] inline float GetLevelDifference(float groundHeightA, float depthA, float groundHeightB, float depthB)
{
    // Not (groundHeightA + depthA) - (groundHeightB + depthB): on high ground, adding a small depth first would round much of it away
    return (groundHeightA - groundHeightB) + (depthA - depthB);
}

/** The flow from A to B after one step, before the friction and LimitFlow. */
[[nodiscard]] inline float UpdateFlow(float flow, float levelDifference, const FlowSettings& settings)
{
    return flow * settings.FlowKept + levelDifference * settings.FlowPerLevel;
}

/**
 * How deep the water is where it passes between two columns (m): from the higher ground of the two up to the higher level.
 * 0 or less if no water reaches over the higher ground.
 */
[[nodiscard]] inline float GetPassedDepth(float groundHeightA, float depthA, float groundHeightB, float depthB)
{
    // Not the levels minus the higher ground, for the same reason as in GetLevelDifference
    const float higherBy = groundHeightA - groundHeightB;
    return std::max(depthA + std::min(higherBy, 0.0f), depthB - std::max(higherBy, 0.0f));
}

/**
 * What the friction of the ground leaves of a flow in one step. It never turns the flow around.
 *
 * For each meter of width, the friction changes the flow q by -BottomFriction * PipeDepth * q * |q| / depth^3 each second.
 * The drive of the pipe has the factor PipeDepth too, so the flow at which both are equal does not depend on it.
 * The friction is calculated from the flow after the step, which gives a quadratic equation:
 * after + friction / passedDepth^3 * after * |after| = flow.
 * So the flow it settles at does not depend on the length of the step.
 *
 * @param passedDepth See GetPassedDepth.
 * @param friction FlowSettings::Friction, divided by the part of a whole pipe that the flow has.
 */
[[nodiscard]] inline float GetFlowAfterFriction(float flow, float passedDepth, float friction)
{
    const float cubedDepth = passedDepth * passedDepth * passedDepth;
    // False also for a depth so small that its cube is rounded to 0
    const bool isPassing = cubedDepth > 0.0f;
    // In double, since the ratio can be larger than the largest float in thin water with extreme settings
    const double ratio = 4.0 * friction * std::abs(flow) / (isPassing ? cubedDepth : 1.0f);
    // The quadratic formula, rearranged so that it does not divide by 0 without friction, or lose digits when it is weak
    const float after = static_cast<float>(2.0 * flow / (1.0 + std::sqrt(1.0 + ratio)));
    // Not returned early: TopWater calculates several columns at once, which needs the same calculation for all of them
    return isPassing ? after : 0.0f;
}

/** A flow from A to B, limited to what the column it comes from can give. See GetOutflowScale. */
[[nodiscard]] inline float LimitFlow(float flow, float outflowScaleA, float outflowScaleB)
{
    return flow * (flow > 0.0f ? outflowScaleA : outflowScaleB);
}

// --- One column, with the flows on its four sides ---
/**
 * @struct ColumnFlows
 * @brief The flows on the four sides of a column (m^3/s). Positive along +X or +Y, as in WaterGrids.
 */
struct ColumnFlows
{
    /** From the column before it along X into this one. */
    float FromBeforeX = 0.0f;
    float FromBeforeY = 0.0f;

    /** From this column to the next one along X. */
    float ToNextX = 0.0f;
    float ToNextY = 0.0f;
};

/** Adds a flow that comes into a column from the one before it along an axis. */
inline void AddFlowFromBefore(ColumnFlows& flows, int32_t axis, float flow)
{
    float& side = axis == core::AxisX ? flows.FromBeforeX : flows.FromBeforeY;
    side += flow;
}

/** Adds a flow from a column to the next one along an axis. */
inline void AddFlowToNext(ColumnFlows& flows, int32_t axis, float flow)
{
    float& side = axis == core::AxisX ? flows.ToNextX : flows.ToNextY;
    side += flow;
}

/** The flows of a column through two sets of pipes together. */
[[nodiscard]] inline ColumnFlows AddFlows(const ColumnFlows& a, const ColumnFlows& b)
{
    return ColumnFlows{
        a.FromBeforeX + b.FromBeforeX,
        a.FromBeforeY + b.FromBeforeY,
        a.ToNextX + b.ToNextX,
        a.ToNextY + b.ToNextY,
    };
}

/** The sum of the flows that leave a column (0 or more). The flows that enter it are not subtracted. */
[[nodiscard]] inline float GetOutflow(const ColumnFlows& flows)
{
    return std::max(-flows.FromBeforeX, 0.0f) + std::max(-flows.FromBeforeY, 0.0f) + std::max(flows.ToNextX, 0.0f) + std::max(flows.ToNextY, 0.0f);
}

/** The part of the outflow that the water of a column is enough for in one step (0 to 1). */
[[nodiscard]] inline float GetOutflowScale(float depth, float outflow, const FlowSettings& settings)
{
    const float outflowDepth = outflow * settings.DepthPerFlow;
    const bool isEnough = outflowDepth <= depth;
    // Divided in both cases, for the same reason as in GetFlowAfterFriction
    const float scale = depth / (isEnough ? 1.0f : outflowDepth);
    return isEnough ? 1.0f : scale;
}

/**
 * The velocity of the water in a column (m/s): the average of the flows on its two sides along each axis,
 * divided by the area of the water they pass through. 0 if the column is shallower than MinWaterVelocityDepth.
 */
[[nodiscard]] inline WaterVelocity GetVelocity(const ColumnFlows& flows, float depth, float cellSize)
{
    if (depth < MinWaterVelocityDepth)
    {
        return WaterVelocity{};
    }
    const float area = depth * cellSize;
    return WaterVelocity{
        0.5f * (flows.FromBeforeX + flows.ToNextX) / area,
        0.5f * (flows.FromBeforeY + flows.ToNextY) / area,
    };
}

/** The depth of a column after the flows on its sides moved water for one step. */
[[nodiscard]] inline float MoveDepth(float depth, const ColumnFlows& flows, const FlowSettings& settings)
{
    const float netInflow = (flows.FromBeforeX + flows.FromBeforeY) - (flows.ToNextX + flows.ToNextY);
    // The flows were limited, so only rounding can take a column that is drained completely below 0
    return std::max(depth + netInflow * settings.DepthPerFlow, 0.0f);
}
} // namespace fudo::water
