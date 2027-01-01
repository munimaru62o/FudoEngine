// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/wind/WindDesc.h"

#include <cmath>

#include "WindMath.h"
#include "fudo/core/grid/CellBoxLayout.h"

namespace fudo::wind
{
core::ValidationResult Validate(const WindDesc& desc)
{
    if (const core::ValidationResult space = core::Validate(GetWindSpace(desc.CellSize)); space.HasError())
    {
        return space;
    }
    if (desc.CellSize < MinWindCellSize || desc.CellSize > MaxWindCellSize)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WindDesc::CellSize must be from MinWindCellSize to MaxWindCellSize");
    }
    if (core::IsEmpty(desc.Cells))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WindDesc::Cells is empty");
    }
    if (core::HasMoreCellsThan(desc.Cells, core::CellBoxLayout::MaxCellCount))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WindDesc::Cells has more cells than CellBoxLayout::MaxCellCount");
    }
    if (!std::isfinite(desc.StepSeconds) || desc.StepSeconds <= 0.0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WindDesc::StepSeconds must be more than 0");
    }
    if (desc.PressureIterations < 1 || desc.PressureIterations > MaxWindPressureIterations)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WindDesc::PressureIterations must be from 1 to MaxWindPressureIterations");
    }
    if (!IsWithinMaxSpeed(desc.AmbientWind))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "each component of WindDesc::AmbientWind must be within MaxWindSpeed");
    }
    return core::MakeSuccess();
}
} // namespace fudo::wind
