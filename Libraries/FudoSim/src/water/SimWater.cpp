// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/sim/water/Water.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <variant>

#include "ChunkActivity.h"
#include "LowerLayers.h"
#include "LowerSurfaces.h"
#include "LowerWater.h"
#include "TopWater.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "WaterSurfaceBlend.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/grid/ChunkNeighborReader.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/GridBlend.h"

namespace fudo::sim
{
namespace
{
using water::ChunkReader;
using water::FloatGrid;
using water::GetColumnFlows;

/** The value of a column, or nullptr if its chunk does not exist. The coordinates are int64_t, since they can be one past int32_t. */
const float* TryGetAt(const FloatGrid& grid, int64_t x, int64_t y)
{
    if (!core::IsInCoordRange(x) || !core::IsInCoordRange(y))
    {
        return nullptr;
    }
    return grid.TryGet(core::ColumnCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) });
}
} // namespace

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

core::Result<Water> Water::Create(const WaterDesc& desc, double gravity)
{
    if (const core::ValidationResult valid = Validate(desc, gravity); valid.HasError())
    {
        return core::Unexpected{ valid.GetError() };
    }
    return Water(desc, gravity);
}

Water::Water(const WaterDesc& desc, double gravity)
    : Desc(desc)
    , Gravity(gravity)
    , Top(std::make_unique<water::TopWater>(desc.Space))
    , Lower(std::make_unique<water::LowerWater>())
{
}

// Here, where TopWater and LowerWater are complete
Water::Water(Water&&) noexcept = default;
Water::~Water() = default;
Water& Water::operator=(Water&&) noexcept = default;

core::ValidationResult Water::CreateChunk(
    const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights, std::span<const LowerWaterLayer> lowerLayers)
{
    if (Top->GetGrids().GroundHeights.HasChunk(chunk))
    {
        return core::MakeError(core::ErrorCode::AlreadyExists, "the water chunk already exists");
    }
    if (const core::ValidationResult valid = ValidateGroundHeights(groundHeights); valid.HasError())
    {
        return valid;
    }
    if (const core::ValidationResult valid = water::LowerLayers::Validate(groundHeights, lowerLayers); valid.HasError())
    {
        return valid;
    }

    Top->CreateChunk(chunk, groundHeights);
    Lower->CreateChunk(Top->GetGrids(), lowerLayers);
    ++GroundRevision;
    ChunkRevisions.push_back(++Revision);
    return core::MakeSuccess();
}

core::ValidationResult Water::SetGroundHeights(
    const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights, std::span<const LowerWaterLayer> lowerLayers)
{
    const std::optional<int32_t> index = Top->GetGrids().GroundHeights.FindChunkIndex(chunk);
    if (!index.has_value())
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "the water chunk does not exist");
    }
    if (const core::ValidationResult valid = ValidateGroundHeights(groundHeights); valid.HasError())
    {
        return valid;
    }
    if (const core::ValidationResult valid = water::LowerLayers::Validate(groundHeights, lowerLayers); valid.HasError())
    {
        return valid;
    }
    Lower->SetGround(*Top, *index, groundHeights, lowerLayers);
    ++GroundRevision;

    // Water that is pushed out can go into the chunks next to it, and the flows between them can change
    ++Revision;
    const auto markChanged = [this](const std::optional<int32_t>& changed) {
        if (changed.has_value())
        {
            ChunkRevisions[static_cast<std::size_t>(*changed)] = Revision;
        }
    };
    const core::ChunkNeighbors neighbors = GetTopGrids().Depths.FindNeighbors(chunk);
    markChanged(index);
    std::ranges::for_each(neighbors.Befores, markChanged);
    std::ranges::for_each(neighbors.Nexts, markChanged);
    return core::MakeSuccess();
}

core::ValidationResult Water::ValidateGroundHeights(std::span<const float> groundHeights) const
{
    if (groundHeights.size() != static_cast<std::size_t>(core::GetCellsPerChunk(Desc.Space)))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "a water chunk needs one ground height for each of its columns");
    }
    // False for NaN too
    const auto isInRange = [](float height) { return std::abs(height) <= MaxGroundHeight; };
    if (!std::all_of(groundHeights.begin(), groundHeights.end(), isInRange))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the ground heights must be within MaxGroundHeight");
    }
    return core::MakeSuccess();
}

core::ValidationResult Water::Enqueue(const WaterCommand& command)
{
    if (const core::ValidationResult valid = std::visit([this](const auto& typed) { return ValidateCommand(typed); }, command); valid.HasError())
    {
        return valid;
    }
    Commands.Push(command);
    return core::MakeSuccess();
}

core::ValidationResult Water::ValidateCommand(const AddWaterCommand& command) const
{
    const core::Result<core::ColumnCoord> column = core::TryWorldToCell(Desc.Space, command.Position);
    if (column.HasError())
    {
        return core::Unexpected{ column.GetError() };
    }
    if (!GetTopGrids().Depths.HasChunk(core::CellToChunk(Desc.Space, *column)))
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "there is no water chunk at the position");
    }
    const double addedDepth = command.Volume / core::GetCellArea(Desc.Space);
    // Written so that NaN fails too
    if (!(command.Volume > 0.0f && addedDepth <= MaxAddedDepth))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "AddWaterCommand::Volume must be more than 0 and not deeper than MaxAddedDepth");
    }
    return core::MakeSuccess();
}

core::Result<core::ColumnBox> Water::FindPlacementColumns(const core::WorldPos& min, const core::WorldPos& max) const
{
    // Written so that NaN fails too
    if (!(min.Z <= max.Z))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the bottom of the box must not be above its top");
    }
    return GetTopGrids().Depths.FindCellsInWorldBox(min, max);
}

core::ValidationResult Water::ValidateCommand(const SetWaterSourceCommand& command) const
{
    const core::Result<core::ColumnBox> columns = FindPlacementColumns(command.Min, command.Max);
    if (columns.HasError())
    {
        return core::Unexpected{ columns.GetError() };
    }
    const double stepDepth =
        command.VolumePerSecond * Desc.StepSeconds / (static_cast<double>(core::GetColumnCount(*columns)) * core::GetCellArea(Desc.Space));
    // Written so that NaN fails too
    if (!(command.VolumePerSecond > 0.0f && stepDepth <= MaxAddedDepth))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument,
            "SetWaterSourceCommand::VolumePerSecond must be more than 0, and one step of it not deeper than MaxAddedDepth");
    }
    return core::MakeSuccess();
}

core::ValidationResult Water::ValidateCommand(const SetWaterDrainCommand& command) const
{
    const core::Result<core::ColumnBox> columns = FindPlacementColumns(command.Min, command.Max);
    return columns.HasError() ? core::ValidationResult{ core::Unexpected{ columns.GetError() } } : core::MakeSuccess();
}

const water::WaterGrids& Water::GetTopGrids() const
{
    return Top->GetGrids();
}

void Water::Step()
{
    ApplyCommands();
    ApplySourcesAndDrains();

    // LowerWater does each part after TopWater, and corrects the top layer where it is joined to lower ones
    water::WaterGrids& grids = Top->GetGrids();
    const water::FlowSettings settings = water::MakeFlowSettings(Desc, Gravity);
    {
        const core::ProfileScope scope(Profiler, "Fudo Water Flows");
        Top->UpdateFlows(settings);
        Lower->UpdateFlows(grids, settings);
        if (settings.Friction > 0.0f)
        {
            Top->ApplyFriction(settings);
            Lower->ApplyFriction(grids, settings);
        }
        Top->UpdateOutflowScales(settings);
        Lower->UpdateOutflowScales(grids, settings);
        Top->LimitFlows();
        Lower->LimitFlows(grids);
    }
    {
        const core::ProfileScope scope(Profiler, "Fudo Water Move");
        Top->MoveWater(settings);
        Lower->MoveWater(grids, settings);
    }
    UpdateChunkRevisions();
}

void Water::UpdateChunkRevisions()
{
    ++Revision;
    const auto hasChanged = [](const water::ChunkActivity& activity) {
        // Also after its flows ended: they were set to 0, and a drain can have taken the last water
        return activity.HasFlowsAround || activity.HadFlowsAround;
    };
    for (int32_t i = 0; i < GetChunkCount(); ++i)
    {
        if (hasChanged(GetTopGrids().GetActivity(i)) || hasChanged(GetLower().GetLayers().GetActivity(i)))
        {
            ChunkRevisions[static_cast<std::size_t>(i)] = Revision;
        }
    }
}

void Water::ApplyCommands()
{
    const double cellArea = core::GetCellArea(Desc.Space);
    // Enqueue checked each command, and chunks are never removed, so the checks still hold
    const auto apply = [this, cellArea]<class T>(const T& command) {
        if constexpr (std::same_as<T, AddWaterCommand>)
        {
            const core::ColumnCoord column = core::WorldToCell(Desc.Space, command.Position);
            const std::optional<int32_t> chunk = Top->GetGrids().Depths.FindChunkIndex(core::CellToChunk(Desc.Space, column));
            FUDO_ASSERT_MSG(chunk.has_value(), "the water chunk must exist");
            const int32_t index = core::LocalToIndex(Desc.Space, core::CellToLocal(Desc.Space, column));
            const water::LayerId layer = Lower->GetLayers().FindLayer(*chunk, index, command.Position.Z);
            Lower->GetDepth(Top->GetGrids(), layer) += static_cast<float>(command.Volume / cellArea);
        }
        else if constexpr (std::same_as<T, SetWaterSourceCommand>)
        {
            const core::ColumnBox columns = *core::WorldBoxToCells(Desc.Space, command.Min, command.Max);
            const double stepDepth = command.VolumePerSecond * Desc.StepSeconds / (static_cast<double>(core::GetColumnCount(columns)) * cellArea);
            const double height = (command.Min.Z + command.Max.Z) / 2.0;
            SourcesById.insert_or_assign(command.Id, PlacedSource{ columns, height, static_cast<float>(stepDepth) });
        }
        else if constexpr (std::same_as<T, RemoveWaterSourceCommand>)
        {
            SourcesById.erase(command.Id);
        }
        else if constexpr (std::same_as<T, SetWaterDrainCommand>)
        {
            const core::ColumnBox columns = *core::WorldBoxToCells(Desc.Space, command.Min, command.Max);
            DrainsById.insert_or_assign(command.Id, PlacedDrain{ columns, command.Min.Z, command.Max.Z });
        }
        else
        {
            static_assert(std::same_as<T, RemoveWaterDrainCommand>);
            DrainsById.erase(command.Id);
        }
    };
    Commands.ConsumeAll([&apply](const WaterCommand& command) { std::visit(apply, command); });
}

void Water::ApplySourcesAndDrains()
{
    water::WaterGrids& grids = Top->GetGrids();
    // The layers are found at every step, since the ground can have changed
    const water::LowerLayers& layers = Lower->GetLayers();
    // Calls fn(chunk index, column index) for each column of a box. Enqueue checked that all of them are in a chunk
    const auto forEachColumn = [&](const core::ColumnBox& columns, const auto& fn) {
        core::ForEachColumnInBox(columns, [&](const core::ColumnCoord& column) {
            const std::optional<int32_t> chunk = grids.Depths.FindChunkIndex(core::CellToChunk(Desc.Space, column));
            FUDO_ASSERT_MSG(chunk.has_value(), "the water chunk must exist");
            fn(*chunk, core::LocalToIndex(Desc.Space, core::CellToLocal(Desc.Space, column)));
        });
    };
    for (const auto& entry : SourcesById)
    {
        const PlacedSource& source = entry.second;
        forEachColumn(source.Columns,
            [&](int32_t chunk, int32_t column) { Lower->GetDepth(grids, layers.FindLayer(chunk, column, source.Height)) += source.StepDepth; });
    }
    for (const auto& entry : DrainsById)
    {
        const PlacedDrain& drain = entry.second;
        forEachColumn(drain.Columns, [&](int32_t chunk, int32_t column) {
            layers.ForEachLayerBetween(chunk, column, drain.Bottom, drain.Top, [&](const water::LayerId& id) { Lower->GetDepth(grids, id) = 0.0f; });
        });
    }
}

void Water::GetVelocities(int32_t index, std::span<WaterVelocity> velocities) const
{
    const water::WaterGrids& top = GetTopGrids();
    const bool hasRightSize = velocities.size() == static_cast<std::size_t>(core::GetCellsPerChunk(Desc.Space));
    FUDO_ASSERT_MSG(hasRightSize, "velocities must have one element for each column of a chunk");
    if (!hasRightSize)
    {
        return;
    }
    const core::ColumnChunkCoord chunk = top.Depths.GetChunkCoord(index);
    const ChunkReader flowsX(top.FlowsX, chunk);
    const ChunkReader flowsY(top.FlowsY, chunk);
    const std::span<const float> depths = top.Depths.GetChunkData(index);
    const float cellSize = static_cast<float>(Desc.Space.CellSize);
    // Where the top layer is joined to lower ones, the water also flows through those pipes
    const std::span<const water::ColumnFlows> lowerFlows = GetLower().GetTopFlows(index);
    core::ForEachColumnInChunk(Desc.Space, [&](std::size_t column, const core::ColumnCoord& local) {
        const water::ColumnFlows flows = GetColumnFlows(flowsX, flowsY, local);
        velocities[column] = water::GetVelocity(lowerFlows.empty() ? flows : water::AddFlows(flows, lowerFlows[column]), depths[column], cellSize);
    });
}

WaterVelocity Water::GetColumnVelocity(const core::ColumnCoord& column) const
{
    const water::WaterGrids& top = GetTopGrids();
    // Nothing flows through the edge of the water, as in GetColumnFlows
    const auto flowOrZero = [](const float* flow) { return flow != nullptr ? *flow : 0.0f; };
    const water::ColumnFlows flows{
        flowOrZero(TryGetAt(top.FlowsX, int64_t{ column.X } - 1, column.Y)),
        flowOrZero(TryGetAt(top.FlowsY, column.X, int64_t{ column.Y } - 1)),
        top.FlowsX.Get(column),
        top.FlowsY.Get(column),
    };
    const int32_t chunk = *top.Depths.FindChunkIndex(core::CellToChunk(Desc.Space, column));
    const std::size_t index = static_cast<std::size_t>(core::LocalToIndex(Desc.Space, core::CellToLocal(Desc.Space, column)));
    const std::span<const water::ColumnFlows> lowerFlows = GetLower().GetTopFlows(chunk);
    return water::GetVelocity(lowerFlows.empty() ? flows : water::AddFlows(flows, lowerFlows[index]),
        top.Depths.GetChunkData(chunk)[index],
        static_cast<float>(Desc.Space.CellSize));
}

WaterLayer Water::GetLayer(const water::LayerId& id) const
{
    if (id.Layer != water::TopLayer)
    {
        return GetLower().GetLayer(id, static_cast<float>(Desc.Space.CellSize));
    }
    const water::WaterGrids& top = GetTopGrids();
    const std::size_t index = static_cast<std::size_t>(id.Column);
    const core::ColumnCoord firstColumn = core::ChunkToCell(Desc.Space, top.Depths.GetChunkCoord(id.Chunk));
    return WaterLayer{
        top.GroundHeights.GetChunkData(id.Chunk)[index],
        std::numeric_limits<float>::infinity(),
        top.Depths.GetChunkData(id.Chunk)[index],
        GetColumnVelocity(firstColumn + core::IndexToLocal(Desc.Space, id.Column)),
    };
}

void Water::ForEachLayer(const core::ColumnCoord& column, core::FunctionRef<void(const WaterLayer&)> fn) const
{
    const std::optional<int32_t> chunk = GetTopGrids().Depths.FindChunkIndex(core::CellToChunk(Desc.Space, column));
    if (!chunk.has_value())
    {
        return;
    }
    const int32_t index = core::LocalToIndex(Desc.Space, core::CellToLocal(Desc.Space, column));
    fn(GetLayer(water::LayerId{ *chunk, index, water::TopLayer }));
    GetLower().ForEachLayer(*chunk, index, static_cast<float>(Desc.Space.CellSize), fn);
}

void Water::ForEachLowerLayer(int32_t index, core::FunctionRef<void(const core::ColumnCoord&, const WaterLayer&)> fn) const
{
    const core::ColumnCoord firstColumn = core::ChunkToCell(Desc.Space, GetTopGrids().Depths.GetChunkCoord(index));
    GetLower().ForEachLayerInChunk(index, static_cast<float>(Desc.Space.CellSize), [&](int32_t column, const WaterLayer& layer) {
        fn(firstColumn + core::IndexToLocal(Desc.Space, column), layer);
    });
}

void Water::ForEachLowerSurface(int32_t index, core::FunctionRef<void(std::span<const LowerSurfaceColumn>)> fn) const
{
    water::ForEachLowerSurface(GetTopGrids(), GetLower().GetLayers(), index, [this](const water::LayerId& id) { return GetLayer(id); }, fn);
}

bool Water::GetLowerSurfaceHeights(int32_t index, std::span<SurfaceHeights> heights) const
{
    const bool hasRightSize = heights.size() == static_cast<std::size_t>(core::GetCellsPerChunk(Desc.Space));
    FUDO_ASSERT_MSG(hasRightSize, "heights must have one element for each column of a chunk");
    return hasRightSize && water::GetLowerSurfaceHeights(GetTopGrids(), GetLower().GetLayers(), index, heights);
}

int32_t Water::GetChunkCount() const
{
    return GetTopGrids().Depths.GetChunkCount();
}

core::ChunkView<float, core::ColumnSpace> Water::GetDepthView(int32_t index) const
{
    return GetTopGrids().Depths.GetChunkView(index);
}

core::ChunkView<float, core::ColumnSpace> Water::GetGroundHeightView(int32_t index) const
{
    return GetTopGrids().GroundHeights.GetChunkView(index);
}

float Water::GetDepth(const core::ColumnCoord& column) const
{
    const float* depth = GetTopGrids().Depths.TryGet(column);
    return depth != nullptr ? *depth : 0.0f;
}

const float* Water::TryGetGroundHeight(const core::ColumnCoord& column) const
{
    return GetTopGrids().GroundHeights.TryGet(column);
}

std::optional<water::LayerId> Water::FindLayerId(const core::WorldPos& pos) const
{
    const core::Result<core::ColumnCoord> column = core::TryWorldToCell(Desc.Space, pos);
    if (column.HasError())
    {
        return std::nullopt;
    }
    const std::optional<int32_t> chunk = GetTopGrids().Depths.FindChunkIndex(core::CellToChunk(Desc.Space, *column));
    if (!chunk.has_value())
    {
        return std::nullopt;
    }
    return GetLower().GetLayers().FindLayer(*chunk, core::LocalToIndex(Desc.Space, core::CellToLocal(Desc.Space, *column)), pos.Z);
}

std::optional<WaterLayer> Water::FindLayer(const core::WorldPos& pos) const
{
    const std::optional<water::LayerId> id = FindLayerId(pos);
    return id.has_value() ? std::optional(GetLayer(*id)) : std::nullopt;
}

std::optional<WaterSurface> Water::FindSurface(const core::WorldPos& pos) const
{
    const water::WaterGrids& top = GetTopGrids();
    const std::optional<water::LayerId> id = FindLayerId(pos);
    if (!id.has_value())
    {
        return std::nullopt;
    }
    // The four columns whose centers are around the position
    constexpr double CenterOffset = 0.5;
    const core::AxisBlend x = core::GetAxisBlend(pos.X, Desc.Space.CellSize, CenterOffset);
    const core::AxisBlend y = core::GetAxisBlend(pos.Y, Desc.Space.CellSize, CenterOffset);
    std::array<std::optional<water::ColumnWater>, 4> columns;
    for (std::size_t i = 0; i < columns.size(); ++i)
    {
        // In the order of BlendColumns: along X first, then along Y. A column past int32_t has no chunk
        const int64_t columnX = x.First + static_cast<int64_t>(i % 2);
        const int64_t columnY = y.First + static_cast<int64_t>(i / 2);
        if (!core::IsInCoordRange(columnX) || !core::IsInCoordRange(columnY))
        {
            continue;
        }
        const core::ColumnCoord around{ static_cast<int32_t>(columnX), static_cast<int32_t>(columnY) };
        const std::optional<int32_t> chunk = top.Depths.FindChunkIndex(core::CellToChunk(Desc.Space, around));
        if (!chunk.has_value())
        {
            continue;
        }
        // Only the water that is open to the layer of the position, so the water on a bridge does not mix with the water under it
        const int32_t index = core::LocalToIndex(Desc.Space, core::CellToLocal(Desc.Space, around));
        if (const std::optional<water::LayerId> open = GetLower().GetLayers().FindLayerOpenTo(top, *id, *chunk, index, pos.Z); open.has_value())
        {
            const WaterLayer layer = GetLayer(*open);
            columns[i] = water::ColumnWater{ layer.Floor, layer.Depth, layer.Velocity };
        }
        else
        {
            // A wall, which counts as a dry column like a cliff next to open water.
            // Left out instead, the depth would jump at the entrance of a tunnel, where the wall is a cliff for the open column
            columns[i] = water::ColumnWater{ GetLayer(GetLower().GetLayers().FindLayer(*chunk, index, pos.Z)).Floor, 0.0f, WaterVelocity{} };
        }
    }
    return water::BlendColumns(columns, static_cast<float>(x.Fraction), static_cast<float>(y.Fraction));
}

bool Water::IsUnderwater(const core::WorldPos& pos) const
{
    const std::optional<WaterLayer> layer = FindLayer(pos);
    if (!layer.has_value())
    {
        return false;
    }
    // Always below the ceiling, since the layer was found by the height
    const double heightAboveFloor = pos.Z - static_cast<double>(layer->Floor);
    return heightAboveFloor >= 0.0 && heightAboveFloor < static_cast<double>(layer->Depth);
}
} // namespace fudo::sim
