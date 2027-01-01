// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/base/Result.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/water/Api.h"

namespace fudo::water
{
/**
 * @struct WaterDesc
 * @brief The settings of the water.
 *
 * @note The defaults are intentionally invalid, so a WaterDesc whose values were never set fails Validate().
 */
struct WaterDesc
{
    core::ColumnSpace Space;

    /** The time that one Step advances (s). More than 0. */
    double StepSeconds = 0.0;

    /**
     * The depth of the pipes that join neighboring columns (m). More than 0.
     * Waves travel at sqrt(gravity * PipeDepth) m/s, whatever the real depth of the water is,
     * so use the typical depth of the water in the game. Larger values need a shorter step (see Validate).
     */
    double PipeDepth = 0.0;

    /**
     * How fast flows lose their speed (1/s). 0 or more.
     * A flow that nothing drives falls to exp(-FlowDamping) of its speed in one second.
     *
     * @note It slows deep and shallow water alike, so on a slope it limits how much water can flow down
     *       to gravity * PipeDepth * slope / FlowDamping (m^3/s for each meter of width). More than that piles up.
     *       With 0 and no BottomFriction, waves never settle.
     */
    double FlowDamping = 0.0;

    /**
     * How strongly the ground slows the water that flows over it (a drag coefficient, without a unit). 0 or more.
     * It slows shallow water far more than deep water, so a river on a slope gets a depth instead of running thin and fast:
     * with a flow of q m^3/s for each meter of its width and little FlowDamping,
     * about (BottomFriction * q^2 / (gravity * slope))^(1/3) m, whatever the PipeDepth is.
     * About 0.013 is typical for a river, and larger values make it deeper and slower. With 0 there is no friction.
     */
    double BottomFriction = 0.0;

    /**
     * How slow the water has to be to come to rest: the largest flow for each meter of width (m^2/s). 0 or more, and 0 for never.
     * A chunk where every flow stays below it for a second is left out of the steps until something moves its water again,
     * so still water costs almost nothing. About 1e-5 is typical: water of 1 m that moves 1 cm in 1000 seconds.
     *
     * @note Water that rests keeps the small differences in its level, and a very thin film of water stays on a slope.
     *       Larger values let the water rest sooner, but leave larger differences.
     */
    double RestFlow = 0.0;
};

/**
 * Fails with ErrorCode::InvalidArgument if a value breaks its rule, if gravity is not more than 0,
 * if StepSeconds is too long for the other values,
 * or if the values are so large or small that the calculation could overflow.
 *
 * With too long a step the water overshoots the level it moves toward, by more at each step, and never calms down.
 * The limit depends only on the settings, so the water stays stable whatever state it is in.
 * It is at most about 0.7 * CellSize / sqrt(gravity * PipeDepth) seconds, and shorter with strong damping.
 * With the gravity of the Earth, that is 0.22 s for a CellSize and a PipeDepth of 1 m.
 *
 * @param gravity The acceleration of gravity (m/s^2), pulling down along -Z.
 *                Not in WaterDesc, since a world has one gravity for everything that uses it (see world::WorldDesc::Gravity).
 */
[[nodiscard]] FUDO_WATER_API core::ValidationResult Validate(const WaterDesc& desc, double gravity);
} // namespace fudo::water
