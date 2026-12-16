// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <cmath>

#include "fudo/sim/water/Water.h"

namespace fudo::sim::detail
{
// The calculations of the virtual pipe method for one column or one side between two columns.
// They only use their arguments. Water applies them to every column.

/** The acceleration of gravity (m/s^2). */
inline constexpr double Gravity = 9.81;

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

/** The part of a flow that is left after one step of damping. */
[[nodiscard]] inline double GetFlowKept(const WaterDesc& desc)
{
    return std::exp(-desc.FlowDamping * desc.StepSeconds);
}

[[nodiscard]] inline FlowSettings MakeFlowSettings(const WaterDesc& desc)
{
    // A pipe is as wide as a column and PipeDepth deep, and as long as the distance between two columns.
    // So gravity * (width * depth) / length * time is gravity * depth * time.
    return FlowSettings{
        static_cast<float>(Gravity * desc.PipeDepth * desc.StepSeconds),
        static_cast<float>(GetFlowKept(desc)),
        static_cast<float>(desc.StepSeconds / (desc.Space.CellSize * desc.Space.CellSize)),
    };
}

/**
 * Whether waves do not grow from step to step with these settings.
 *
 * The wave that grows first is the shortest one, where every column is the opposite of its neighbors (like a chessboard).
 * One step changes its height x to x' = (1 + kept - s) * x - kept * xBefore, with s = 8 * courant^2.
 * The factor 8 is the 4 neighbors times 2, since a neighbor is as far below the average as the column is above it.
 * It does not grow while s < 2 * (1 + kept).
 */
[[nodiscard]] inline bool IsFlowStable(const WaterDesc& desc)
{
    // How many columns a wave crosses in one step
    const double courant = std::sqrt(Gravity * desc.PipeDepth) * desc.StepSeconds / desc.Space.CellSize;
    return courant * courant < (1.0 + GetFlowKept(desc)) / 4.0;
}

/** How much higher the water level of column A is than that of column B (m). */
[[nodiscard]] inline float GetLevelDifference(float groundA, float depthA, float groundB, float depthB)
{
    // Not (groundA + depthA) - (groundB + depthB): on high ground, adding a small depth first would round much of it away
    return (groundA - groundB) + (depthA - depthB);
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

/** The depth of a column after the flows on its sides moved water for one step. */
[[nodiscard]] inline float MoveDepth(float depth, const ColumnFlows& flows, const FlowSettings& settings)
{
    const float netInflow = (flows.FromBeforeX + flows.FromBeforeY) - (flows.ToNextX + flows.ToNextY);
    // The flows were limited, so only rounding can take a column that is drained completely below 0
    return std::max(depth + netInflow * settings.DepthPerFlow, 0.0f);
}
} // namespace fudo::sim::detail
