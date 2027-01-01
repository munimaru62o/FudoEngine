// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/wind/Wind.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <variant>

#include "WindField.h"
#include "WindMath.h"
#include "fudo/core/base/Assert.h"

namespace fudo::wind
{
namespace
{
/** The share of the gap to its velocity that a force closes in one step: more than 0 and at most 1. */
[[nodiscard]] float GetPullShare(float rate, double stepSeconds)
{
    // expm1 keeps a tiny share that 1 - exp would round to 0. A share below the smallest float (a rate of about 1e-44 or less)
    // still becomes the smallest one, so every force pulls
    const double share = -std::expm1(-static_cast<double>(rate) * stepSeconds);
    return std::max(static_cast<float>(share), std::numeric_limits<float>::denorm_min());
}
} // namespace

core::Result<Wind> Wind::Create(const WindDesc& desc)
{
    if (const core::ValidationResult valid = Validate(desc); valid.HasError())
    {
        return core::Unexpected{ valid.GetError() };
    }
    return Wind(desc);
}

Wind::Wind(const WindDesc& desc)
    : Desc(desc)
    , Field(std::make_unique<WindField>(GetWindSpace(desc.CellSize), desc.Cells, desc.AmbientWind))
{
}

// Here, where WindField is complete
Wind::Wind(Wind&&) noexcept = default;
Wind::~Wind() = default;
Wind& Wind::operator=(Wind&&) noexcept = default;

core::GridSpace Wind::GetSpace() const
{
    return Field->GetSpace();
}

core::CellBoxLayout Wind::GetLayout() const
{
    return Field->GetLayout();
}

core::ValidationResult Wind::SetObstacles(const core::CellBox& cells, std::span<const WindObstacle> obstacles)
{
    if (core::IsEmpty(cells))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the box of obstacles has no cells");
    }
    // Exactly as many cells as obstacles: not more than them, and more than one fewer
    const int64_t obstacleCount = static_cast<int64_t>(obstacles.size());
    const bool hasOneEach = !core::HasMoreCellsThan(cells, obstacleCount) && core::HasMoreCellsThan(cells, obstacleCount - 1);
    if (!hasOneEach)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "there must be one obstacle for each cell of the box");
    }
    // Written so that NaN fails too
    const auto isShare = [](float share) { return share >= 0.0f && share <= 1.0f; };
    for (const WindObstacle& obstacle : obstacles)
    {
        if (!isShare(obstacle.SolidShare) || !std::ranges::all_of(obstacle.NextOpenShares, isShare))
        {
            return core::MakeError(core::ErrorCode::InvalidArgument, "the shares of an obstacle must be from 0 to 1");
        }
    }
    if (!core::IsInBox(Desc.Cells, cells.Min) || !core::IsInBox(Desc.Cells, cells.Max))
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "a cell of the box of obstacles is outside the cells of the wind");
    }
    Field->SetObstacles(cells, obstacles);
    ++Revision;
    return core::MakeSuccess();
}

core::ValidationResult Wind::Enqueue(const WindCommand& command)
{
    if (const core::ValidationResult valid = std::visit([this](const auto& typed) { return ValidateCommand(typed); }, command); valid.HasError())
    {
        return valid;
    }
    Commands.Push(command);
    return core::MakeSuccess();
}

core::ValidationResult Wind::ValidateCommand(const SetAmbientWindCommand& command) const
{
    if (!IsWithinMaxSpeed(command.Wind))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "each component of SetAmbientWindCommand::Wind must be within MaxWindSpeed");
    }
    return core::MakeSuccess();
}

core::ValidationResult Wind::ValidateCommand(const SetWindForceCommand& command) const
{
    if (!IsWithinMaxSpeed(command.Wind))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "each component of SetWindForceCommand::Wind must be within MaxWindSpeed");
    }
    // Written so that NaN fails too
    if (!(command.Rate > 0.0f && std::isfinite(command.Rate)))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "SetWindForceCommand::Rate must be more than 0 and finite");
    }
    const core::Result<core::CellBox> cells = core::WorldBoxToCells(GetSpace(), command.Min, command.Max);
    if (cells.HasError())
    {
        return core::Unexpected{ cells.GetError() };
    }
    if (core::IsEmpty(*cells))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the box of the force has no cell center inside");
    }
    if (!core::IsInBox(Desc.Cells, cells->Min) || !core::IsInBox(Desc.Cells, cells->Max))
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "a cell of the box of the force is outside the cells of the wind");
    }
    return core::MakeSuccess();
}

void Wind::Step()
{
    // Enqueue checked each command, and the cells of the wind do not change, so the checks still hold
    Commands.ConsumeAll([this](const WindCommand& command) { std::visit([this](const auto& typed) { Apply(typed); }, command); });
    {
        const core::ProfileScope scope(Profiler, "Fudo Wind Advect");
        Field->UpdateFreeFaces();
        Field->Advect(Desc.StepSeconds);
    }
    {
        const core::ProfileScope scope(Profiler, "Fudo Wind Divergences");
        ApplyForces();
        Field->UpdateDivergences();
    }
    {
        const core::ProfileScope scope(Profiler, "Fudo Wind Pressure");
        Field->SolvePressures(Desc.PressureIterations);
    }
    {
        const core::ProfileScope scope(Profiler, "Fudo Wind Velocities");
        Field->SubtractPressureGradients();
    }
    ++Revision;
}

void Wind::Apply(const SetAmbientWindCommand& command)
{
    Field->SetAmbientWind(command.Wind);
}

void Wind::Apply(const SetWindForceCommand& command)
{
    const core::CellBox cells = *core::WorldBoxToCells(GetSpace(), command.Min, command.Max);
    ForcesById.insert_or_assign(command.Id, PlacedForce{ cells, command.Wind, command.Rate });
}

void Wind::Apply(const RemoveWindForceCommand& command)
{
    ForcesById.erase(command.Id);
}

void Wind::ApplyForces()
{
    for (const auto& entry : ForcesById)
    {
        const PlacedForce& force = entry.second;
        Field->Pull(force.Cells, force.Wind, GetPullShare(force.Rate, Desc.StepSeconds));
    }
}

WindVelocity Wind::GetAmbientWind() const
{
    return Field->GetAmbientWind();
}

const float* Wind::TryGetSolidShare(const core::CellCoord& cell) const
{
    const core::CellBoxLayout& layout = Field->GetLayout();
    return layout.Contains(cell) ? &Field->GetSolidShare(layout.ToIndex(layout.ToLocal(cell))) : nullptr;
}

const float* Wind::TryGetNextOpenShare(const core::CellCoord& cell, int32_t axis) const
{
    const bool isAxis = axis >= 0 && axis < core::CellCoord::AxisCount;
    FUDO_ASSERT_MSG(isAxis, "the axis must be X, Y or Z");
    const core::CellBoxLayout& layout = Field->GetLayout();
    if (!isAxis || !layout.Contains(cell))
    {
        return nullptr;
    }
    return &Field->GetNextOpenShare(layout.ToIndex(layout.ToLocal(cell)), axis);
}

WindVelocity Wind::FindVelocity(const core::WorldPos& pos) const
{
    return Field->FindVelocity(pos);
}

void Wind::GetVelocities(std::span<WindVelocity> velocities) const
{
    const bool hasRightSize = velocities.size() == static_cast<std::size_t>(Field->GetLayout().GetCellCount());
    FUDO_ASSERT_MSG(hasRightSize, "velocities must have one element for each cell of the wind");
    if (hasRightSize)
    {
        Field->GetVelocities(velocities);
    }
}
} // namespace fudo::wind
