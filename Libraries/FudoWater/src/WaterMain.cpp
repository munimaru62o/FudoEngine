// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/water/Water.h"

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

#include "TopWater.h"
#include "WaterChunkActivity.h"
#include "WaterFlow.h"
#include "WaterGrids.h"
#include "WaterRest.h"
#include "WaterSurfaceBlend.h"
#include "WaterfallFinder.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/grid/ChunkNeighborReader.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/GridBlend.h"
#include "lower/LowerWater.h"
#include "lower/LowerWaterLayers.h"
#include "lower/LowerWaterSurfaces.h"

namespace fudo::water
{
namespace
{
/** The depth that a command adds to its column (m). */
double GetAddedDepth(const AddWaterCommand& command, const WaterDesc& desc)
{
    return command.Volume / core::GetCellArea(desc.Space);
}

/** The depth that a source adds to each of its columns in one step (m). */
double GetStepDepth(const SetWaterSourceCommand& command, const core::ColumnBox& columns, const WaterDesc& desc)
{
    return command.VolumePerSecond * desc.StepSeconds / (static_cast<double>(core::GetColumnCount(columns)) * core::GetCellArea(desc.Space));
}

/**
 * All flows of a column of the top layer. Where it is joined to lower layers, the water also flows through those pipes.
 *
 * @param gridFlows  Those between the top layers, from the grids.
 * @param lowerFlows LowerWater::GetTopToLowerFlows of the chunk.
 */
ColumnFlows AddLowerFlows(const ColumnFlows& gridFlows, std::span<const ColumnFlows> lowerFlows, std::size_t column)
{
    return lowerFlows.empty() ? gridFlows : AddFlows(gridFlows, lowerFlows[column]);
}
} // namespace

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
    , Top(std::make_unique<TopWater>(desc.Space))
    , Lower(std::make_unique<LowerWater>())
    , Rest(std::make_unique<WaterRest>(desc.StepSeconds))
    , LowerSurfaces(std::make_unique<LowerWaterSurfaces>(Top->GetGrids(), Lower->GetLayers()))
{
}

// Here, where the classes of the members are complete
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
    if (const core::ValidationResult valid = ValidateGround(groundHeights, lowerLayers); valid.HasError())
    {
        return valid;
    }

    Top->CreateChunk(chunk, groundHeights);
    Lower->CreateChunk(Top->GetGrids(), lowerLayers);
    // Its revision is set right after, together with those of the chunks next to it
    ChunkRevisions.push_back(0);
    Rest->AddChunk();
    MarkGroundChanged(GetChunkCount() - 1);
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
    if (const core::ValidationResult valid = ValidateGround(groundHeights, lowerLayers); valid.HasError())
    {
        return valid;
    }
    // E.g. after an edit deep under the ground, or of only the material. Readers would update all that depends on the ground
    const bool isSameGround = std::ranges::equal(groundHeights, GetTopGrids().GroundHeights.GetChunkData(*index));
    if (isSameGround && std::ranges::equal(lowerLayers, GetLower().GetLayers().GetChunk(*index).Layers))
    {
        return core::MakeSuccess();
    }
    Lower->SetGround(*Top, *index, groundHeights, lowerLayers);
    MarkGroundChanged(*index);
    return core::MakeSuccess();
}

core::ValidationResult Water::ValidateGround(std::span<const float> groundHeights, std::span<const LowerWaterLayer> lowerLayers) const
{
    if (groundHeights.size() != static_cast<std::size_t>(core::GetCellsPerChunk(Desc.Space)))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "a water chunk needs one ground height for each of its columns");
    }
    // False for NaN too
    const auto isInRange = [](float height) { return std::abs(height) <= MaxWaterGroundHeight; };
    if (!std::all_of(groundHeights.begin(), groundHeights.end(), isInRange))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the ground heights must be within MaxWaterGroundHeight");
    }
    return LowerWaterLayers::Validate(groundHeights, lowerLayers);
}

void Water::MarkGroundChanged(int32_t index)
{
    ++GroundRevision;
    LowerSurfaces->RemoveShapesAround(index);

    ++Revision;
    const FloatGrid& depths = GetTopGrids().Depths;
    depths.ForEachChunkAndNeighbor(depths.GetChunkCoord(index), [this](int32_t chunk) {
        ChunkRevisions[static_cast<std::size_t>(chunk)] = Revision;
        // The water next to the chunk can flow into it now
        WakeUp(chunk);
    });
}

void Water::WakeUp(int32_t index)
{
    Rest->WakeUp(index);
    // So its revision goes up at the next step even if the water that rested is gone then
    Top->GetGrids().Activities[static_cast<std::size_t>(index)] = WaterChunkActivity{};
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
    // Written so that NaN fails too
    if (!(command.Volume > 0.0f && GetAddedDepth(command, Desc) <= MaxAddedWaterDepth))
    {
        return core::MakeError(
            core::ErrorCode::InvalidArgument, "AddWaterCommand::Volume must be more than 0 and not deeper than MaxAddedWaterDepth");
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
    // Written so that NaN fails too
    if (!(command.VolumePerSecond > 0.0f && GetStepDepth(command, *columns, Desc) <= MaxAddedWaterDepth))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument,
            "SetWaterSourceCommand::VolumePerSecond must be more than 0, and one step of it not deeper than MaxAddedWaterDepth");
    }
    return core::MakeSuccess();
}

core::ValidationResult Water::ValidateCommand(const SetWaterDrainCommand& command) const
{
    const core::Result<core::ColumnBox> columns = FindPlacementColumns(command.Min, command.Max);

    if (columns.HasError())
    {
        return core::Unexpected{ columns.GetError() };
    }
    return core::MakeSuccess();
}

const WaterGrids& Water::GetTopGrids() const
{
    return Top->GetGrids();
}

void Water::Step()
{
    ApplyCommands();
    ApplySourcesAndDrains();

    // LowerWater does each part after TopWater, since it corrects the top layer
    WaterGrids& grids = Top->GetGrids();

    // The same at each step. Not kept, since it is cheap to calculate and FlowSettings is not public
    const FlowSettings settings = MakeFlowSettings(Desc, Gravity);
    if (settings.RestFlow > 0.0f)
    {
        UpdateRest(settings.RestFlow);
    }
    {
        const core::ProfileScope scope(Profiler, "Fudo Water Flows");
        Lower->KeepTopFlows(grids);
        Top->UpdateFlows(*Rest, settings);
        Lower->UpdateFlows(grids, *Rest, settings);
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

void Water::UpdateRest(float restFlow)
{
    const WaterGrids& grids = GetTopGrids();
    const LowerWaterLayers& layers = GetLower().GetLayers();
    const auto isFlowing = [&](int32_t chunk) { return Top->HasFlowFrom(chunk, restFlow) || Lower->HasFlowFrom(chunk, restFlow); };
    const auto isCalculated = [&](int32_t chunk) { return grids.GetActivity(chunk).HasFlowsAround || layers.GetActivity(chunk).HasFlowsAround; };
    const auto getNeighbors = [&grids](int32_t chunk) { return grids.Depths.FindNeighbors(grids.Depths.GetChunkCoord(chunk)); };
    Rest->Update(isFlowing, isCalculated, getNeighbors);
}

void Water::UpdateChunkRevisions()
{
    ++Revision;
    const auto hasChanged = [](const WaterChunkActivity& activity) {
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
    // Enqueue checked each command, and chunks are never removed, so the checks still hold
    const auto apply = [this]<class T>(const T& command) {
        if constexpr (std::same_as<T, AddWaterCommand>)
        {
            WaterGrids& grids = Top->GetGrids();
            const auto [chunk, column] = grids.Depths.GetCellPlace(core::WorldToCell(Desc.Space, command.Position));
            const LayerId layer = Lower->GetLayers().FindLayer(chunk, column, command.Position.Z);
            Lower->AddDepth(grids, layer, static_cast<float>(GetAddedDepth(command, Desc)));
            WakeUp(chunk);
        }
        else if constexpr (std::same_as<T, SetWaterSourceCommand>)
        {
            const core::ColumnBox columns = *core::WorldBoxToCells(Desc.Space, command.Min, command.Max);
            const double height = (command.Min.Z + command.Max.Z) / 2.0;
            SourcesById.insert_or_assign(command.Id, PlacedSource{ columns, height, static_cast<float>(GetStepDepth(command, columns, Desc)) });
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
    WaterGrids& grids = Top->GetGrids();
    // The layers are found at every step, since the ground can have changed
    const LowerWaterLayers& layers = Lower->GetLayers();

    // Enqueue checked that all the columns of the boxes are in a chunk
    for (const auto& entry : SourcesById)
    {
        const PlacedSource& source = entry.second;
        core::ForEachColumnInBox(source.Columns, [&](const core::ColumnCoord& coord) {
            const auto [chunk, column] = grids.Depths.GetCellPlace(coord);
            const LayerId layer = layers.FindLayer(chunk, column, source.Height);
            Lower->AddDepth(grids, layer, source.StepDepth);
            WakeUp(chunk);
        });
    }
    for (const auto& entry : DrainsById)
    {
        const PlacedDrain& drain = entry.second;
        core::ForEachColumnInBox(drain.Columns, [&](const core::ColumnCoord& coord) {
            const auto [chunk, column] = grids.Depths.GetCellPlace(coord);
            layers.ForEachLayerBetween(chunk, column, drain.Bottom, drain.Top, [&](const LayerId& id) {
                if (IsWet(layers.GetDepth(grids, id)))
                {
                    Lower->SetDepth(grids, id, 0.0f);
                    WakeUp(id.Chunk);
                }
            });
        });
    }
}

std::optional<WaterLayer> Water::FindLayer(const core::WorldPos& pos) const
{
    const std::optional<LayerId> id = FindLayerId(pos);
    return id.has_value() ? std::optional(GetLayer(*id)) : std::nullopt;
}

std::optional<LayerId> Water::FindLayerId(const core::WorldPos& pos) const
{
    const core::Result<core::ColumnCoord> column = core::TryWorldToCell(Desc.Space, pos);
    if (column.HasError())
    {
        return std::nullopt;
    }
    const std::optional<core::CellPlace> place = GetTopGrids().Depths.FindCellPlace(*column);
    if (!place.has_value())
    {
        return std::nullopt;
    }
    return GetLower().GetLayers().FindLayer(place->Chunk, place->Cell, pos.Z);
}

WaterLayer Water::GetLayer(const LayerId& id) const
{
    if (id.Layer != TopLayer)
    {
        return GetLower().GetLayer(id, static_cast<float>(Desc.Space.CellSize));
    }
    const WaterGrids& top = GetTopGrids();
    const std::size_t index = static_cast<std::size_t>(id.Column);
    const float depth = top.Depths.GetChunkData(id.Chunk)[index];
    const ColumnFlows flows = AddLowerFlows(GetColumnFlows(top, id.Chunk, id.Column), GetLower().GetTopToLowerFlows(id.Chunk), index);
    return WaterLayer{
        top.GroundHeights.GetChunkData(id.Chunk)[index],
        std::numeric_limits<float>::infinity(),
        depth,
        GetVelocity(flows, depth, static_cast<float>(Desc.Space.CellSize)),
    };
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

std::optional<WaterSurface> Water::FindSurface(const core::WorldPos& pos) const
{
    const std::optional<LayerId> id = FindLayerId(pos);
    if (!id.has_value())
    {
        return std::nullopt;
    }
    // The four columns whose centers are around the position
    constexpr double CenterOffset = 0.5;
    const core::AxisBlend x = core::GetAxisBlend(pos.X, Desc.Space.CellSize, CenterOffset);
    const core::AxisBlend y = core::GetAxisBlend(pos.Y, Desc.Space.CellSize, CenterOffset);
    std::array<std::optional<ColumnWater>, 4> columns;
    for (std::size_t i = 0; i < columns.size(); ++i)
    {
        // In the order of BlendColumns: along X first, then along Y. A column past int32_t has no chunk
        const int64_t columnX = x.First + static_cast<int64_t>(i % 2);
        const int64_t columnY = y.First + static_cast<int64_t>(i / 2);
        if (const std::optional<core::ColumnCoord> column = core::TryMakeCoord<core::ColumnCoord>(columnX, columnY); column.has_value())
        {
            columns[i] = FindColumnWaterOpenTo(*id, *column, pos.Z);
        }
    }
    return BlendColumns(columns, static_cast<float>(x.Fraction), static_cast<float>(y.Fraction));
}

std::optional<ColumnWater> Water::FindColumnWaterOpenTo(const LayerId& from, const core::ColumnCoord& column, double height) const
{
    const WaterGrids& top = GetTopGrids();
    const std::optional<core::CellPlace> place = top.Depths.FindCellPlace(column);
    if (!place.has_value())
    {
        return std::nullopt;
    }
    const LowerWaterLayers& layers = GetLower().GetLayers();

    // Only the water that is open to the layer, so the water on a bridge does not mix with the water under it
    if (const std::optional<LayerId> open = layers.FindLayerOpenTo(top, from, place->Chunk, place->Cell, height); open.has_value())
    {
        const WaterLayer layer = GetLayer(*open);
        return ColumnWater{ layer.Floor, layer.Depth, layer.Velocity };
    }

    // A wall, which counts as a dry column like a cliff next to open water.
    // Left out instead, the depth would jump at the entrance of a tunnel, where the wall is a cliff for the open column
    const LayerId wall = layers.FindLayer(place->Chunk, place->Cell, height);
    return ColumnWater{ GetLayer(wall).Floor, 0.0f, WaterVelocity{} };
}

void Water::ForEachLayer(const core::ColumnCoord& column, core::FunctionRef<void(const WaterLayer&)> fn) const
{
    const std::optional<core::CellPlace> place = GetTopGrids().Depths.FindCellPlace(column);
    if (!place.has_value())
    {
        return;
    }
    fn(GetLayer(LayerId{ place->Chunk, place->Cell, TopLayer }));
    GetLower().ForEachLayer(place->Chunk, place->Cell, static_cast<float>(Desc.Space.CellSize), fn);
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

void Water::GetVelocities(int32_t index, std::span<WaterVelocity> velocities) const
{
    const WaterGrids& top = GetTopGrids();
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
    const std::span<const ColumnFlows> lowerFlows = GetLower().GetTopToLowerFlows(index);
    core::ForEachColumnInChunk(Desc.Space, [&](std::size_t column, const core::ColumnCoord& local) {
        const ColumnFlows flows = AddLowerFlows(GetColumnFlows(flowsX, flowsY, local), lowerFlows, column);
        velocities[column] = GetVelocity(flows, depths[column], cellSize);
    });
}

void Water::ForEachLowerLayer(int32_t index, core::FunctionRef<void(const core::ColumnCoord&, const WaterLayer&)> fn) const
{
    const core::ColumnCoord firstColumn = core::ChunkToCell(Desc.Space, GetTopGrids().Depths.GetChunkCoord(index));
    GetLower().ForEachLayerInChunk(index, static_cast<float>(Desc.Space.CellSize), [&](int32_t column, const WaterLayer& layer) {
        fn(firstColumn + core::IndexToLocal(Desc.Space, column), layer);
    });
}

void Water::ForEachWaterfall(int32_t index, float minDrop, core::FunctionRef<void(const Waterfall&)> fn) const
{
    ForEachWaterfallInChunk(GetTopGrids(), GetLower().GetLayers(), index, minDrop, fn);
}

void Water::ForEachLowerSurface(int32_t index, core::FunctionRef<void(std::span<const LowerWaterSurfaceColumn>)> fn) const
{
    LowerSurfaces->ForEachSurface(index, [this](const LayerId& id) { return GetLayer(id); }, fn);
}

bool Water::GetLowerSurfaceHeights(int32_t index, std::span<HeightRange> heights) const
{
    const bool hasRightSize = heights.size() == static_cast<std::size_t>(core::GetCellsPerChunk(Desc.Space));
    FUDO_ASSERT_MSG(hasRightSize, "heights must have one element for each column of a chunk");
    return hasRightSize && LowerSurfaces->GetHeights(index, heights);
}

uint64_t Water::GetLowerSurfaceRevision(int32_t index) const
{
    return LowerSurfaces->GetRevision(index, ChunkRevisions);
}
} // namespace fudo::water
