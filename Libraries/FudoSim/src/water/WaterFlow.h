// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/water/Water.h"

namespace fudo::sim::water
{
// The calculations of the virtual pipe method for one column or one side between two columns.
// They only use their arguments. Water applies them to every column.
// gravity is the acceleration of gravity (m/s^2), as Water::Create was given it.

// The range of the factors of FlowSettings. Like the limits of the input in Water.h,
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
 * @brief The factors of one step, calculated once from a WaterDesc.
 */
struct FlowSettings
{
    /** How much flow one step adds for each meter of level difference (m^3/s per m). */
    float FlowPerLevel = 0.0f;

    /** The part of a flow that is left after one step of damping (0 to 1). */
    float FlowKept = 0.0f;

    /** How much one step of a flow changes the depth of a column (m per m^3/s). */
    float DepthPerFlow = 0.0f;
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

/**
 * Whether the factors are from MinFlowFactor to MaxFlowFactor.
 * FlowKept is not checked, since it is always from 0 to 1, and 0 only means that no flow is kept.
 */
[[nodiscard]] inline bool AreFactorsInRange(const WaterDesc& desc, double gravity)
{
    // False for NaN too
    const auto isInRange = [](double factor) { return factor >= MinFlowFactor && factor <= MaxFlowFactor; };
    return isInRange(GetFlowPerLevel(desc, gravity)) && isInRange(GetDepthPerFlow(desc));
}

/** @param desc Must have passed Validate() with gravity, which checks the range of the factors. */
[[nodiscard]] inline FlowSettings MakeFlowSettings(const WaterDesc& desc, double gravity)
{
    return FlowSettings{
        static_cast<float>(GetFlowPerLevel(desc, gravity)),
        static_cast<float>(GetFlowKept(desc)),
        static_cast<float>(GetDepthPerFlow(desc)),
    };
}

/**
 * Whether waves do not grow from step to step with these settings.
 *
 * The wave that grows first is the shortest one, where every column is the opposite of its neighbors (like a chessboard).
 * One step changes its height x to x' = (1 + kept - s) * x - kept * xBefore, with s = 8 * courant^2.
 * The factor 8 is the 4 neighbors times 2, since a neighbor is as far below the average as the column is above it.
 * It does not grow while s < 2 * (1 + kept), so courant^2 has to be below (1 + kept) / 4. StabilityMargin is applied to that.
 */
[[nodiscard]] inline bool IsFlowStable(const WaterDesc& desc, double gravity)
{
    // How many columns a wave crosses in one step
    const double courant = std::sqrt(gravity * desc.PipeDepth) * desc.StepSeconds / desc.Space.CellSize;
    return courant * courant < StabilityMargin * (1.0 + GetFlowKept(desc)) / 4.0;
}

/** How much higher the water level of column A is than that of column B (m). */
[[nodiscard]] inline float GetLevelDifference(float groundHeightA, float depthA, float groundHeightB, float depthB)
{
    // Not (groundHeightA + depthA) - (groundHeightB + depthB): on high ground, adding a small depth first would round much of it away
    return (groundHeightA - groundHeightB) + (depthA - depthB);
}

/** The flow from A to B after one step, before LimitFlow. */
[[nodiscard]] inline float UpdateFlow(float flow, float levelDifference, const FlowSettings& settings)
{
    return flow * settings.FlowKept + levelDifference * settings.FlowPerLevel;
}

/**
 * @struct ColumnFlows
 * @brief The flows on the four sides of a column (m^3/s). Positive along +X or +Y, as Water keeps them.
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

/** The flow on the side of a column toward the one before it along an axis. */
[[nodiscard]] inline float& GetSideBefore(ColumnFlows& flows, int32_t axis)
{
    return axis == core::AxisX ? flows.FromBeforeX : flows.FromBeforeY;
}

/** The flow on the side of a column toward the next one along an axis. */
[[nodiscard]] inline float& GetSideNext(ColumnFlows& flows, int32_t axis)
{
    return axis == core::AxisX ? flows.ToNextX : flows.ToNextY;
}

/** The flows of a column through two sets of pipes together. */
[[nodiscard]] inline ColumnFlows AddFlows(const ColumnFlows& a, const ColumnFlows& b)
{
    return ColumnFlows{ a.FromBeforeX + b.FromBeforeX, a.FromBeforeY + b.FromBeforeY, a.ToNextX + b.ToNextX, a.ToNextY + b.ToNextY };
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
    return outflowDepth <= depth ? 1.0f : depth / outflowDepth;
}

/** A flow from A to B, limited to what the column it comes from can give. */
[[nodiscard]] inline float LimitFlow(float flow, float outflowScaleA, float outflowScaleB)
{
    return flow * (flow > 0.0f ? outflowScaleA : outflowScaleB);
}

/**
 * The velocity of the water in a column (m/s): the average of the flows on its two sides along each axis,
 * divided by the area of the water they pass through (the depth times the width of the column).
 * 0 if the column is shallower than MinVelocityDepth.
 */
[[nodiscard]] inline WaterVelocity GetVelocity(const ColumnFlows& flows, float depth, float cellSize)
{
    if (depth < MinVelocityDepth)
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
} // namespace fudo::sim::water
