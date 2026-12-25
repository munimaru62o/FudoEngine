// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/sim/water/WaterDesc.h"

#include <cmath>

#include "WaterFlow.h"

namespace fudo::sim
{
core::ValidationResult Validate(const WaterDesc& desc, double gravity)
{
    if (const core::ValidationResult space = core::Validate(desc.Space); space.HasError())
    {
        return space;
    }
    if (!std::isfinite(desc.StepSeconds) || desc.StepSeconds <= 0.0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WaterDesc::StepSeconds must be more than 0");
    }
    if (!std::isfinite(desc.PipeDepth) || desc.PipeDepth <= 0.0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WaterDesc::PipeDepth must be more than 0");
    }
    if (!std::isfinite(desc.FlowDamping) || desc.FlowDamping < 0.0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WaterDesc::FlowDamping must be 0 or more");
    }
    if (!std::isfinite(desc.BottomFriction) || desc.BottomFriction < 0.0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WaterDesc::BottomFriction must be 0 or more");
    }
    if (!std::isfinite(gravity) || gravity <= 0.0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the gravity of the water must be more than 0");
    }
    if (!water::AreFactorsInRange(desc, gravity))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument,
            "CellSize, StepSeconds, PipeDepth or BottomFriction of the WaterDesc, or the gravity, is too large or too small");
    }
    if (!water::IsFlowStable(desc, gravity))
    {
        return core::MakeError(
            core::ErrorCode::InvalidArgument, "WaterDesc::StepSeconds is too long for CellSize, PipeDepth, FlowDamping and the gravity");
    }
    return core::MakeSuccess();
}
} // namespace fudo::sim
