// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/sim/water/Water.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <variant>

#include "WaterFlow.h"
#include "WaterSurfaceBlend.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/space/ColumnSpace.h"

namespace fudo::sim
{
namespace
{
using FloatGrid = core::DenseChunkedGrid<float, core::ColumnSpace>;

/** Whether a coordinate of a column or a chunk, in int64_t since it can be one past int32_t, is within int32_t. */
bool IsInInt32Range(int64_t x, int64_t y)
{
    constexpr int64_t First = std::numeric_limits<int32_t>::min();
    constexpr int64_t Last = std::numeric_limits<int32_t>::max();
    return x >= First && x <= Last && y >= First && y <= Last;
}

/**
 * @class ChunkReader
 * @brief Reads the values of one chunk, and of the columns right next to it in the neighboring chunks.
 *
 * The neighboring chunks are looked up once, and not for every column at the edge.
 */
class ChunkReader
{
  public:
    ChunkReader(const FloatGrid& grid, const core::ColumnChunkCoord& chunk)
        : Space(grid.GetSpace())
        , Size(core::GetChunkSizeInCells(Space))
        , Center(FindChunk(grid, chunk.X, chunk.Y))
        , BeforeX(FindChunk(grid, int64_t{ chunk.X } - 1, chunk.Y))
        , BeforeY(FindChunk(grid, chunk.X, int64_t{ chunk.Y } - 1))
        , NextX(FindChunk(grid, int64_t{ chunk.X } + 1, chunk.Y))
        , NextY(FindChunk(grid, chunk.X, int64_t{ chunk.Y } + 1))
    {
    }

  public:
    /** The value of a column of the chunk. */
    [[nodiscard]] float Get(int32_t x, int32_t y) const { return Center[ToIndex(x, y)]; }

    // The value of the column next to (x, y), or nullptr if there is no chunk there (the edge of the water).
    // A pointer and not a std::optional<float>, which made a Step about three times slower when measured with MSVC.

    [[nodiscard]] const float* TryGetBeforeX(int32_t x, int32_t y) const { return x > 0 ? At(Center, x - 1, y) : At(BeforeX, Size - 1, y); }
    [[nodiscard]] const float* TryGetBeforeY(int32_t x, int32_t y) const { return y > 0 ? At(Center, x, y - 1) : At(BeforeY, x, Size - 1); }
    [[nodiscard]] const float* TryGetNextX(int32_t x, int32_t y) const { return x < Size - 1 ? At(Center, x + 1, y) : At(NextX, 0, y); }
    [[nodiscard]] const float* TryGetNextY(int32_t x, int32_t y) const { return y < Size - 1 ? At(Center, x, y + 1) : At(NextY, x, 0); }

  private:
    /** The values of a chunk, or an empty span if it does not exist. The coordinates are int64_t, since they can be one past int32_t. */
    [[nodiscard]] static std::span<const float> FindChunk(const FloatGrid& grid, int64_t x, int64_t y)
    {
        if (!IsInInt32Range(x, y))
        {
            return {};
        }
        return grid.FindChunkData(core::ColumnChunkCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) });
    }

    [[nodiscard]] std::size_t ToIndex(int32_t x, int32_t y) const
    {
        return static_cast<std::size_t>(core::LocalToIndex(Space, core::ColumnCoord{ x, y }));
    }

    /** The value of a column of a chunk, or nullptr if the chunk does not exist. */
    [[nodiscard]] const float* At(std::span<const float> chunk, int32_t x, int32_t y) const
    {
        return !chunk.empty() ? &chunk[ToIndex(x, y)] : nullptr;
    }

  private:
    core::ColumnSpace Space;
    int32_t Size;

    // The values of each chunk, in the order of LocalToIndex. Empty if the chunk does not exist.

    std::span<const float> Center;
    std::span<const float> BeforeX;
    std::span<const float> BeforeY;
    std::span<const float> NextX;
    std::span<const float> NextY;
};

/** The flows on the sides of a column. Nothing flows through the edge of the water. */
water::ColumnFlows GetColumnFlows(const ChunkReader& flowsX, const ChunkReader& flowsY, int32_t x, int32_t y)
{
    const float* fromBeforeX = flowsX.TryGetBeforeX(x, y);
    const float* fromBeforeY = flowsY.TryGetBeforeY(x, y);
    return water::ColumnFlows{
        fromBeforeX != nullptr ? *fromBeforeX : 0.0f,
        fromBeforeY != nullptr ? *fromBeforeY : 0.0f,
        flowsX.Get(x, y),
        flowsY.Get(x, y),
    };
}

/** The value of a column, or nullptr if its chunk does not exist. The coordinates are int64_t, since they can be one past int32_t. */
const float* TryGetAt(const FloatGrid& grid, int64_t x, int64_t y)
{
    if (!IsInInt32Range(x, y))
    {
        return nullptr;
    }
    return grid.TryGet(core::ColumnCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) });
}

/** Calls fn(index, x, y) for every column of a chunk, in the order of LocalToIndex. */
template <class Fn>
    requires std::invocable<Fn&, std::size_t, int32_t, int32_t>
void ForEachColumn(const core::ColumnSpace& space, Fn&& fn)
{
    const int32_t size = core::GetChunkSizeInCells(space);
    std::size_t index = 0;
    for (int32_t y = 0; y < size; ++y)
    {
        for (int32_t x = 0; x < size; ++x, ++index)
        {
            std::invoke(fn, index, x, y);
        }
    }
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
    if (!std::isfinite(gravity) || gravity <= 0.0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the gravity of the water must be more than 0");
    }
    if (!water::AreFactorsInRange(desc, gravity))
    {
        return core::MakeError(
            core::ErrorCode::InvalidArgument, "CellSize, StepSeconds or PipeDepth of the WaterDesc, or the gravity, is too large or too small");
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
    , GroundHeights(desc.Space)
    , Depths(desc.Space)
    , FlowsX(desc.Space)
    , FlowsY(desc.Space)
    , OutflowScales(desc.Space)
{
}

core::ValidationResult Water::CreateChunk(const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights)
{
    if (GroundHeights.HasChunk(chunk))
    {
        return core::MakeError(core::ErrorCode::AlreadyExists, "the water chunk already exists");
    }
    if (const core::ValidationResult valid = ValidateGroundHeights(groundHeights); valid.HasError())
    {
        return valid;
    }

    // In every grid, so that the i-th chunk stays the same one in all of them
    std::copy(groundHeights.begin(), groundHeights.end(), GroundHeights.CreateChunk(chunk, 0.0f).begin());
    Depths.CreateChunk(chunk, 0.0f);
    FlowsX.CreateChunk(chunk, 0.0f);
    FlowsY.CreateChunk(chunk, 0.0f);
    OutflowScales.CreateChunk(chunk, 0.0f);
    return core::MakeSuccess();
}

core::ValidationResult Water::SetGroundHeights(const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights)
{
    const std::span<float> storedHeights = GroundHeights.FindChunkData(chunk);
    if (storedHeights.empty())
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "the water chunk does not exist");
    }
    if (const core::ValidationResult valid = ValidateGroundHeights(groundHeights); valid.HasError())
    {
        return valid;
    }
    std::copy(groundHeights.begin(), groundHeights.end(), storedHeights.begin());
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
    if (!Depths.HasChunk(core::CellToChunk(Desc.Space, *column)))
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

core::ValidationResult Water::ValidateCommand(const SetWaterSourceCommand& command) const
{
    const core::Result<core::ColumnBox> columns = FindColumns(command.Min, command.Max);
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
    const core::Result<core::ColumnBox> columns = FindColumns(command.Min, command.Max);
    return columns.HasError() ? core::ValidationResult{ core::Unexpected{ columns.GetError() } } : core::MakeSuccess();
}

core::Result<core::ColumnBox> Water::FindColumns(const core::WorldPos& min, const core::WorldPos& max) const
{
    const core::Result<core::ColumnBox> columns = core::WorldBoxToCells(Desc.Space, min, max);
    if (columns.HasError())
    {
        return columns;
    }
    if (core::IsEmpty(*columns))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the box has no column center inside");
    }
    if (!Depths.HasChunksOver(*columns))
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "a column of the box is in no water chunk");
    }
    return columns;
}

void Water::Step()
{
    ApplyCommands();
    ApplySourcesAndDrains();
    {
        const core::ProfileScope scope(Profiler, "Fudo Water Flows");
        UpdateFlows();
        UpdateOutflowScales();
        LimitFlows();
    }
    {
        const core::ProfileScope scope(Profiler, "Fudo Water Move");
        MoveWater();
    }
}

void Water::ApplyCommands()
{
    const double cellArea = core::GetCellArea(Desc.Space);
    // Enqueue checked each command, and chunks are never removed, so the checks still hold
    const auto apply = [this, cellArea]<class T>(const T& command) {
        if constexpr (std::same_as<T, AddWaterCommand>)
        {
            float* depth = Depths.TryGet(core::WorldToCell(Desc.Space, command.Position));
            FUDO_ASSERT_MSG(depth != nullptr, "the water chunk must exist");
            *depth += static_cast<float>(command.Volume / cellArea);
        }
        else if constexpr (std::same_as<T, SetWaterSourceCommand>)
        {
            const core::ColumnBox columns = *FindColumns(command.Min, command.Max);
            const double stepDepth = command.VolumePerSecond * Desc.StepSeconds / (static_cast<double>(core::GetColumnCount(columns)) * cellArea);
            SourcesById.insert_or_assign(command.Id, PlacedSource{ columns, static_cast<float>(stepDepth) });
        }
        else if constexpr (std::same_as<T, RemoveWaterSourceCommand>)
        {
            SourcesById.erase(command.Id);
        }
        else if constexpr (std::same_as<T, SetWaterDrainCommand>)
        {
            DrainsById.insert_or_assign(command.Id, PlacedDrain{ *FindColumns(command.Min, command.Max) });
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
    // Enqueue checked that every column of each box is in a chunk
    const auto getDepth = [this](const core::ColumnCoord& column) -> float& {
        float* depth = Depths.TryGet(column);
        FUDO_ASSERT_MSG(depth != nullptr, "the water chunk must exist");
        return *depth;
    };
    for (const auto& entry : SourcesById)
    {
        const PlacedSource& source = entry.second;
        core::ForEachColumnInBox(source.Columns, [&](const core::ColumnCoord& column) { getDepth(column) += source.StepDepth; });
    }
    for (const auto& entry : DrainsById)
    {
        core::ForEachColumnInBox(entry.second.Columns, [&](const core::ColumnCoord& column) { getDepth(column) = 0.0f; });
    }
}

void Water::UpdateFlows()
{
    const water::FlowSettings settings = water::MakeFlowSettings(Desc, Gravity);
    for (int32_t i = 0; i < Depths.GetChunkCount(); ++i)
    {
        const core::ColumnChunkCoord chunk = Depths.GetChunkCoord(i);
        const ChunkReader groundHeights(GroundHeights, chunk);
        const ChunkReader depths(Depths, chunk);
        const std::span<float> flowsX = FlowsX.GetChunkData(i);
        const std::span<float> flowsY = FlowsY.GetChunkData(i);
        ForEachColumn(Desc.Space, [&](std::size_t index, int32_t x, int32_t y) {
            const float groundHeight = groundHeights.Get(x, y);
            const float depth = depths.Get(x, y);
            // At the edge of the water there is no next column, and the flow stays 0
            if (const float* nextGroundHeight = groundHeights.TryGetNextX(x, y); nextGroundHeight != nullptr)
            {
                const float difference = water::GetLevelDifference(groundHeight, depth, *nextGroundHeight, *depths.TryGetNextX(x, y));
                flowsX[index] = water::UpdateFlow(flowsX[index], difference, settings);
            }
            if (const float* nextGroundHeight = groundHeights.TryGetNextY(x, y); nextGroundHeight != nullptr)
            {
                const float difference = water::GetLevelDifference(groundHeight, depth, *nextGroundHeight, *depths.TryGetNextY(x, y));
                flowsY[index] = water::UpdateFlow(flowsY[index], difference, settings);
            }
        });
    }
}

void Water::UpdateOutflowScales()
{
    const water::FlowSettings settings = water::MakeFlowSettings(Desc, Gravity);
    for (int32_t i = 0; i < Depths.GetChunkCount(); ++i)
    {
        const core::ColumnChunkCoord chunk = Depths.GetChunkCoord(i);
        const ChunkReader flowsX(FlowsX, chunk);
        const ChunkReader flowsY(FlowsY, chunk);
        const std::span<const float> depths = Depths.GetChunkData(i);
        const std::span<float> scales = OutflowScales.GetChunkData(i);
        ForEachColumn(Desc.Space, [&](std::size_t index, int32_t x, int32_t y) {
            const float outflow = water::GetOutflow(GetColumnFlows(flowsX, flowsY, x, y));
            scales[index] = water::GetOutflowScale(depths[index], outflow, settings);
        });
    }
}

void Water::LimitFlows()
{
    for (int32_t i = 0; i < Depths.GetChunkCount(); ++i)
    {
        const ChunkReader scales(OutflowScales, Depths.GetChunkCoord(i));
        const std::span<float> flowsX = FlowsX.GetChunkData(i);
        const std::span<float> flowsY = FlowsY.GetChunkData(i);
        ForEachColumn(Desc.Space, [&](std::size_t index, int32_t x, int32_t y) {
            const float scale = scales.Get(x, y);
            if (const float* nextScale = scales.TryGetNextX(x, y); nextScale != nullptr)
            {
                flowsX[index] = water::LimitFlow(flowsX[index], scale, *nextScale);
            }
            if (const float* nextScale = scales.TryGetNextY(x, y); nextScale != nullptr)
            {
                flowsY[index] = water::LimitFlow(flowsY[index], scale, *nextScale);
            }
        });
    }
}

void Water::MoveWater()
{
    const water::FlowSettings settings = water::MakeFlowSettings(Desc, Gravity);
    for (int32_t i = 0; i < Depths.GetChunkCount(); ++i)
    {
        const core::ColumnChunkCoord chunk = Depths.GetChunkCoord(i);
        const ChunkReader flowsX(FlowsX, chunk);
        const ChunkReader flowsY(FlowsY, chunk);
        const std::span<float> depths = Depths.GetChunkData(i);
        ForEachColumn(Desc.Space, [&](std::size_t index, int32_t x, int32_t y) {
            depths[index] = water::MoveDepth(depths[index], GetColumnFlows(flowsX, flowsY, x, y), settings);
        });
    }
}

void Water::GetVelocities(int32_t index, std::span<WaterVelocity> velocities) const
{
    const bool hasRightSize = velocities.size() == static_cast<std::size_t>(core::GetCellsPerChunk(Desc.Space));
    FUDO_ASSERT_MSG(hasRightSize, "velocities must have one element for each column of a chunk");
    if (!hasRightSize)
    {
        return;
    }
    const core::ColumnChunkCoord chunk = Depths.GetChunkCoord(index);
    const ChunkReader flowsX(FlowsX, chunk);
    const ChunkReader flowsY(FlowsY, chunk);
    const std::span<const float> depths = Depths.GetChunkData(index);
    const float cellSize = static_cast<float>(Desc.Space.CellSize);
    ForEachColumn(Desc.Space, [&](std::size_t column, int32_t x, int32_t y) {
        velocities[column] = water::GetVelocity(GetColumnFlows(flowsX, flowsY, x, y), depths[column], cellSize);
    });
}

WaterVelocity Water::GetColumnVelocity(const core::ColumnCoord& column) const
{
    // Nothing flows through the edge of the water, as in GetColumnFlows
    const auto flowOrZero = [](const float* flow) { return flow != nullptr ? *flow : 0.0f; };
    const water::ColumnFlows flows{
        flowOrZero(TryGetAt(FlowsX, int64_t{ column.X } - 1, column.Y)),
        flowOrZero(TryGetAt(FlowsY, column.X, int64_t{ column.Y } - 1)),
        FlowsX.Get(column),
        FlowsY.Get(column),
    };
    return water::GetVelocity(flows, Depths.Get(column), static_cast<float>(Desc.Space.CellSize));
}

float Water::GetDepth(const core::ColumnCoord& column) const
{
    const float* depth = Depths.TryGet(column);
    return depth != nullptr ? *depth : 0.0f;
}

const float* Water::TryGetGroundHeight(const core::ColumnCoord& column) const
{
    return GroundHeights.TryGet(column);
}

std::optional<WaterSurface> Water::FindSurface(const core::WorldPos& pos) const
{
    const core::Result<core::ColumnCoord> column = core::TryWorldToCell(Desc.Space, pos);
    if (column.HasError() || !Depths.HasChunk(core::CellToChunk(Desc.Space, *column)))
    {
        return std::nullopt;
    }
    // The position in columns from the center of column 0, so the four columns around it start at the floor of it
    const double x = pos.X / Desc.Space.CellSize - 0.5;
    const double y = pos.Y / Desc.Space.CellSize - 0.5;
    const double firstX = std::floor(x);
    const double firstY = std::floor(y);

    std::array<water::ColumnWater, 4> waters;
    std::array<const water::ColumnWater*, 4> columns{};
    for (std::size_t i = 0; i < columns.size(); ++i)
    {
        // In the order of BlendColumns: along X first, then along Y. A column past int32_t has no chunk
        const int64_t columnX = static_cast<int64_t>(firstX) + static_cast<int64_t>(i % 2);
        const int64_t columnY = static_cast<int64_t>(firstY) + static_cast<int64_t>(i / 2);
        const float* groundHeight = TryGetAt(GroundHeights, columnX, columnY);
        if (groundHeight == nullptr)
        {
            continue;
        }
        const core::ColumnCoord around{ static_cast<int32_t>(columnX), static_cast<int32_t>(columnY) };
        waters[i] = water::ColumnWater{ *groundHeight, Depths.Get(around), GetColumnVelocity(around) };
        columns[i] = &waters[i];
    }
    return water::BlendColumns(columns, static_cast<float>(x - firstX), static_cast<float>(y - firstY));
}

bool Water::IsUnderwater(const core::WorldPos& pos) const
{
    const core::Result<core::ColumnCoord> column = core::TryWorldToCell(Desc.Space, pos);
    if (column.HasError())
    {
        return false;
    }
    const float* groundHeight = GroundHeights.TryGet(*column);
    if (groundHeight == nullptr)
    {
        return false;
    }
    const double heightAboveGround = pos.Z - static_cast<double>(*groundHeight);
    return heightAboveGround >= 0.0 && heightAboveGround < static_cast<double>(Depths.Get(*column));
}
} // namespace fudo::sim
