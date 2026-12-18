// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/sim/wind/Wind.h"

#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <utility>

#include "WindMath.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/space/BoxChunks.h"

namespace fudo::sim
{
namespace
{
using FloatGrid = core::DenseChunkedGrid<float, core::GridSpace>;

/** X, Y and Z, as the index of an axis (see the operator[] of the coordinates). */
constexpr int32_t AxisCount = core::CellCoord::AxisCount;

/** Whether a value, in int64_t since it can be one past int32_t, is within int32_t. */
[[nodiscard]] bool IsInInt32Range(int64_t value)
{
    return value >= std::numeric_limits<int32_t>::min() && value <= std::numeric_limits<int32_t>::max();
}

/** Whether every component of a wind is within MaxWindSpeed. False for NaN. */
[[nodiscard]] bool IsWithinMaxSpeed(const WindVelocity& wind)
{
    const auto isInRange = [](float speed) { return std::abs(speed) <= MaxWindSpeed; };
    return isInRange(wind.X) && isInRange(wind.Y) && isInRange(wind.Z);
}

/**
 * @class ChunkReader
 * @brief Reads the values of one chunk, and of the cells right next to it in the neighboring chunks.
 *
 * The neighboring chunks are looked up once, and not for every cell at the edge.
 */
template <class T>
class ChunkReader
{
  public:
    using Grid = core::DenseChunkedGrid<T, core::GridSpace>;

  public:
    ChunkReader(const Grid& grid, const core::ChunkCoord& chunk)
        : Space(grid.GetSpace())
        , Size(core::GetChunkSizeInCells(Space))
        , Center(grid.FindChunkData(chunk))
    {
        for (int32_t axis = 0; axis < AxisCount; ++axis)
        {
            Befores[axis] = FindChunk(grid, chunk, axis, -1);
            Nexts[axis] = FindChunk(grid, chunk, axis, 1);
        }
    }

  public:
    /** The value of a cell of the chunk, from its position in the chunk. */
    [[nodiscard]] const T& Get(const core::CellCoord& local) const { return Center[ToIndex(local)]; }

    // The value of the cell next to a cell of the chunk along an axis, or nullptr if there is no chunk there (the edge of the wind)

    [[nodiscard]] const T* TryGetBefore(const core::CellCoord& local, int32_t axis) const
    {
        core::CellCoord neighbor = local;
        if (local[axis] > 0)
        {
            --neighbor[axis];
            return At(Center, neighbor);
        }
        neighbor[axis] = Size - 1;
        return At(Befores[axis], neighbor);
    }

    [[nodiscard]] const T* TryGetNext(const core::CellCoord& local, int32_t axis) const
    {
        core::CellCoord neighbor = local;
        if (local[axis] < Size - 1)
        {
            ++neighbor[axis];
            return At(Center, neighbor);
        }
        neighbor[axis] = 0;
        return At(Nexts[axis], neighbor);
    }

  private:
    /** The values of the chunk next to chunk along an axis, or an empty span if it does not exist. */
    [[nodiscard]] static std::span<const T> FindChunk(const Grid& grid, const core::ChunkCoord& chunk, int32_t axis, int32_t delta)
    {
        if (!IsInInt32Range(int64_t{ chunk[axis] } + delta))
        {
            return {};
        }
        core::ChunkCoord neighbor = chunk;
        neighbor[axis] += delta;
        return grid.FindChunkData(neighbor);
    }

    [[nodiscard]] std::size_t ToIndex(const core::CellCoord& local) const { return static_cast<std::size_t>(core::LocalToIndex(Space, local)); }

    /** The value of a cell of a chunk, or nullptr if the chunk does not exist. */
    [[nodiscard]] const T* At(std::span<const T> chunk, const core::CellCoord& local) const
    {
        return !chunk.empty() ? &chunk[ToIndex(local)] : nullptr;
    }

  private:
    core::GridSpace Space;
    int32_t Size;

    // The values of each chunk, in the order of LocalToIndex. Empty if the chunk does not exist.

    std::span<const T> Center;
    std::array<std::span<const T>, AxisCount> Befores;
    std::array<std::span<const T>, AxisCount> Nexts;
};

/** Calls fn(index, local) for every cell of a chunk, in the order of LocalToIndex. */
template <class Fn>
    requires std::invocable<Fn&, std::size_t, const core::CellCoord&>
void ForEachCell(const core::GridSpace& space, Fn&& fn)
{
    const int32_t size = core::GetChunkSizeInCells(space);
    std::size_t index = 0;
    for (int32_t z = 0; z < size; ++z)
    {
        for (int32_t y = 0; y < size; ++y)
        {
            for (int32_t x = 0; x < size; ++x, ++index)
            {
                std::invoke(fn, index, core::CellCoord{ x, y, z });
            }
        }
    }
}

// How open the faces of a cell are (wind::GetOpenShare).
// A face with no cell beyond it, at the edge of the wind, takes the cell for both sides.

[[nodiscard]] float GetOpenShareToBefore(const ChunkReader<float>& solidShares, const core::CellCoord& local, int32_t axis)
{
    const float solidShare = solidShares.Get(local);
    const float* before = solidShares.TryGetBefore(local, axis);
    return wind::GetOpenShare(before != nullptr ? *before : solidShare, solidShare);
}

[[nodiscard]] float GetOpenShareToNext(const ChunkReader<float>& solidShares, const core::CellCoord& local, int32_t axis)
{
    const float solidShare = solidShares.Get(local);
    const float* next = solidShares.TryGetNext(local, axis);
    return wind::GetOpenShare(solidShare, next != nullptr ? *next : solidShare);
}

/**
 * The velocity along an axis at a position, blended from the faces of that axis around it.
 * A face outside the chunks of the wind has the value outside (the ambient wind along the axis).
 */
[[nodiscard]] float SampleFaces(const FloatGrid& grid, int32_t axis, const core::WorldPos& pos, float outside)
{
    // Outside the chunks the wind is the ambient one, even right next to them, where faces of a chunk are among the corners.
    // TryWorldToCell fails for NaN and for positions outside the range of cell coordinates too
    const core::Result<core::CellCoord> cell = core::TryWorldToCell(grid.GetSpace(), pos);
    if (cell.HasError() || !grid.HasChunk(core::CellToChunk(grid.GetSpace(), *cell)))
    {
        return outside;
    }
    // Beyond this many cells from 0 a position is outside the range of cell coordinates, and has no chunk
    constexpr double MaxCellDistance = 4.0e9;
    const double cellSize = grid.GetSpace().CellSize;
    std::array<int64_t, AxisCount> firsts{};
    std::array<float, AxisCount> fractions{};
    for (int32_t d = 0; d < AxisCount; ++d)
    {
        // The faces of the axis are on the side toward + of their cells along it, and at the centers along the other axes
        const double faceOffset = d == axis ? 1.0 : 0.5;
        const double position = pos[d] / cellSize - faceOffset;
        // Written so that NaN is outside too
        if (!(std::abs(position) < MaxCellDistance))
        {
            return outside;
        }
        const double first = std::floor(position);
        firsts[d] = static_cast<int64_t>(first);
        fractions[d] = static_cast<float>(position - first);
    }

    std::array<float, 8> corners{};
    for (std::size_t i = 0; i < corners.size(); ++i)
    {
        // In the order of BlendCorners: along X first, then Y, then Z
        const int64_t x = firsts[0] + static_cast<int64_t>(i & 1);
        const int64_t y = firsts[1] + static_cast<int64_t>((i >> 1) & 1);
        const int64_t z = firsts[2] + static_cast<int64_t>((i >> 2) & 1);
        const float* value = nullptr;
        if (IsInInt32Range(x) && IsInInt32Range(y) && IsInInt32Range(z))
        {
            value = grid.TryGet(core::CellCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(z) });
        }
        corners[i] = value != nullptr ? *value : outside;
    }
    return wind::BlendCorners(corners, fractions[0], fractions[1], fractions[2]);
}
} // namespace

core::ValidationResult Validate(const WindDesc& desc)
{
    if (const core::ValidationResult space = core::Validate(desc.Space); space.HasError())
    {
        return space;
    }
    if (desc.Space.CellSize < MinWindCellSize || desc.Space.CellSize > MaxWindCellSize)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the CellSize of WindDesc::Space must be from MinWindCellSize to MaxWindCellSize");
    }
    if (!std::isfinite(desc.StepSeconds) || desc.StepSeconds <= 0.0)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WindDesc::StepSeconds must be more than 0");
    }
    if (desc.PressureIterations < 1 || desc.PressureIterations > MaxPressureIterations)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "WindDesc::PressureIterations must be from 1 to MaxPressureIterations");
    }
    if (!IsWithinMaxSpeed(desc.AmbientWind))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "each component of WindDesc::AmbientWind must be within MaxWindSpeed");
    }
    return core::MakeSuccess();
}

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
    , AmbientWind(desc.AmbientWind)
    , VelocitiesX(desc.Space)
    , VelocitiesY(desc.Space)
    , VelocitiesZ(desc.Space)
    , AdvectedVelocitiesX(desc.Space)
    , AdvectedVelocitiesY(desc.Space)
    , AdvectedVelocitiesZ(desc.Space)
    , Divergences(desc.Space)
    , Pressures(desc.Space)
    , NextPressures(desc.Space)
    , SolidShares(desc.Space)
    , Interiors(desc.Space)
{
}

core::ValidationResult Wind::CreateChunk(const core::ChunkCoord& chunk)
{
    if (!core::IsChunkInCellRange(Desc.Space, chunk))
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "the cells of the wind chunk are outside the range of cell coordinates");
    }
    if (VelocitiesX.HasChunk(chunk))
    {
        return core::MakeError(core::ErrorCode::AlreadyExists, "the wind chunk already exists");
    }

    // In every grid, so that the i-th chunk stays the same one in all of them
    VelocitiesX.CreateChunk(chunk, AmbientWind.X);
    VelocitiesY.CreateChunk(chunk, AmbientWind.Y);
    VelocitiesZ.CreateChunk(chunk, AmbientWind.Z);
    AdvectedVelocitiesX.CreateChunk(chunk, 0.0f);
    AdvectedVelocitiesY.CreateChunk(chunk, 0.0f);
    AdvectedVelocitiesZ.CreateChunk(chunk, 0.0f);
    Divergences.CreateChunk(chunk, 0.0f);
    Pressures.CreateChunk(chunk, 0.0f);
    NextPressures.CreateChunk(chunk, 0.0f);
    SolidShares.CreateChunk(chunk, 0.0f);
    Interiors.CreateChunk(chunk, std::uint8_t{ 0 });
    HasNewChunks = true;
    return core::MakeSuccess();
}

core::ValidationResult Wind::SetSolidShares(const core::CellBox& cells, std::span<const float> shares)
{
    if (core::IsEmpty(cells))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the box of solid shares has no cells");
    }
    // Exactly as many cells as shares: not more than them, and more than one fewer
    const int64_t shareCount = static_cast<int64_t>(shares.size());
    const bool hasOneShareEach = !core::HasMoreCellsThan(cells, shareCount) && core::HasMoreCellsThan(cells, shareCount - 1);
    if (!hasOneShareEach)
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "there must be one solid share for each cell of the box");
    }
    for (const float share : shares)
    {
        // Written so that NaN fails too
        if (!(share >= 0.0f && share <= 1.0f))
        {
            return core::MakeError(core::ErrorCode::InvalidArgument, "a solid share must be from 0 to 1");
        }
    }
    bool isInChunks = true;
    core::ForEachChunkInBox(
        Desc.Space, cells, [&](const core::ChunkCoord& chunk, const core::CellBox&) { isInChunks = isInChunks && SolidShares.HasChunk(chunk); });
    if (!isInChunks)
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "a cell of the box of solid shares is in no chunk of the wind");
    }

    // The shares are along X first, then Y, then Z over the whole box, so a row of a chunk starts at its offset in the box.
    // In int64_t, since the offsets of a box that reaches far from 0 do not fit in int32_t, though the box has few cells
    const int64_t boxSizeX = int64_t{ cells.Max.X } - cells.Min.X + 1;
    const int64_t boxSizeY = int64_t{ cells.Max.Y } - cells.Min.Y + 1;
    core::ForEachChunkInBox(Desc.Space, cells, [&](const core::ChunkCoord& chunk, const core::CellBox& local) {
        const std::span<float> chunkShares = SolidShares.FindChunkData(chunk);
        const core::CellCoord origin = core::ChunkToCell(Desc.Space, chunk);
        for (int32_t z = local.Min.Z; z <= local.Max.Z; ++z)
        {
            for (int32_t y = local.Min.Y; y <= local.Max.Y; ++y)
            {
                const int64_t offsetX = int64_t{ origin.X } + local.Min.X - cells.Min.X;
                const int64_t offsetY = int64_t{ origin.Y } + y - cells.Min.Y;
                const int64_t offsetZ = int64_t{ origin.Z } + z - cells.Min.Z;
                std::size_t from = static_cast<std::size_t>((offsetZ * boxSizeY + offsetY) * boxSizeX + offsetX);
                // X is the fastest axis of both, so the cells of a row are next to each other in each
                std::size_t to = static_cast<std::size_t>(core::LocalToIndex(Desc.Space, core::CellCoord{ local.Min.X, y, z }));
                for (int32_t x = local.Min.X; x <= local.Max.X; ++x, ++from, ++to)
                {
                    chunkShares[to] = shares[from];
                }
            }
        }
    });
    return core::MakeSuccess();
}

core::ValidationResult Wind::Enqueue(const SetAmbientWindCommand& command)
{
    if (!IsWithinMaxSpeed(command.Wind))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "each component of SetAmbientWindCommand::Wind must be within MaxWindSpeed");
    }
    Commands.Push(command);
    return core::MakeSuccess();
}

void Wind::Step()
{
    UpdateInteriors();
    ApplyCommands();
    Advect();
    SetFixedFaces();
    UpdateDivergences();
    SolvePressures();
    SubtractPressureGradients();
}

void Wind::UpdateInteriors()
{
    if (!HasNewChunks)
    {
        return;
    }
    HasNewChunks = false;
    for (int32_t i = 0; i < Interiors.GetChunkCount(); ++i)
    {
        // Only whether the neighbors exist is read, so it does not matter that the values are being written
        const ChunkReader<std::uint8_t> cells(Interiors, Interiors.GetChunkCoord(i));
        const std::span<std::uint8_t> interiors = Interiors.GetChunkData(i);
        ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
            bool hasEveryNeighbor = true;
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                hasEveryNeighbor = hasEveryNeighbor && cells.TryGetBefore(local, axis) != nullptr && cells.TryGetNext(local, axis) != nullptr;
            }
            interiors[index] = hasEveryNeighbor ? 1 : 0;
        });
    }
}

void Wind::ApplyCommands()
{
    Commands.ConsumeAll([this](const SetAmbientWindCommand& command) { AmbientWind = command.Wind; });
}

void Wind::Advect()
{
    const std::array<const FloatGrid*, AxisCount> velocities{ &VelocitiesX, &VelocitiesY, &VelocitiesZ };
    const std::array<FloatGrid*, AxisCount> advectedVelocities{ &AdvectedVelocitiesX, &AdvectedVelocitiesY, &AdvectedVelocitiesZ };
    const double halfCell = Desc.Space.CellSize / 2.0;
    for (int32_t i = 0; i < VelocitiesX.GetChunkCount(); ++i)
    {
        const core::CellCoord origin = core::ChunkToCell(Desc.Space, VelocitiesX.GetChunkCoord(i));
        ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
            const core::WorldPos center = core::CellToWorldCenter(Desc.Space, origin + local);
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                core::WorldPos face = center;
                face[axis] += halfCell;
                // The wind at the face: its own velocity along the axis, and the others blended from the faces around it
                std::array<double, AxisCount> wind{};
                for (int32_t d = 0; d < AxisCount; ++d)
                {
                    wind[d] = d == axis ? velocities[axis]->GetChunkData(i)[index] : SampleFaces(*velocities[d], d, face, AmbientWind[d]);
                }
                // Where the air at the face was one step ago. Beyond the chunks, the ambient wind blows in
                const core::WorldPos from{
                    face.X - wind[0] * Desc.StepSeconds,
                    face.Y - wind[1] * Desc.StepSeconds,
                    face.Z - wind[2] * Desc.StepSeconds,
                };
                advectedVelocities[axis]->GetChunkData(i)[index] = SampleFaces(*velocities[axis], axis, from, AmbientWind[axis]);
            }
        });
    }
    std::swap(VelocitiesX, AdvectedVelocitiesX);
    std::swap(VelocitiesY, AdvectedVelocitiesY);
    std::swap(VelocitiesZ, AdvectedVelocitiesZ);
}

void Wind::SetFixedFaces()
{
    const std::array<FloatGrid*, AxisCount> velocities{ &VelocitiesX, &VelocitiesY, &VelocitiesZ };
    for (int32_t i = 0; i < Interiors.GetChunkCount(); ++i)
    {
        const core::ChunkCoord chunk = Interiors.GetChunkCoord(i);
        const ChunkReader<std::uint8_t> interiors(Interiors, chunk);
        const ChunkReader<float> solidShares(SolidShares, chunk);
        ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
            const bool isInterior = interiors.Get(local) != 0;
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                const std::uint8_t* next = interiors.TryGetNext(local, axis);
                const float ambientWind = AmbientWind[axis];
                // A closed face has no wind, even where the ambient wind would blow
                if (GetOpenShareToNext(solidShares, local, axis) <= 0.0f)
                {
                    velocities[axis]->GetChunkData(i)[index] = 0.0f;
                }
                else if (wind::IsAmbientFace(isInterior, next != nullptr && *next != 0, ambientWind))
                {
                    velocities[axis]->GetChunkData(i)[index] = ambientWind;
                }
            }
        });
    }
}

void Wind::UpdateDivergences()
{
    const float cellSize = static_cast<float>(Desc.Space.CellSize);
    for (int32_t i = 0; i < Divergences.GetChunkCount(); ++i)
    {
        const core::ChunkCoord chunk = Divergences.GetChunkCoord(i);
        const ChunkReader<std::uint8_t> interiors(Interiors, chunk);
        const ChunkReader<float> solidShares(SolidShares, chunk);
        const std::array<ChunkReader<float>, AxisCount> velocities{
            ChunkReader<float>(VelocitiesX, chunk),
            ChunkReader<float>(VelocitiesY, chunk),
            ChunkReader<float>(VelocitiesZ, chunk),
        };
        const std::span<float> divergences = Divergences.GetChunkData(i);
        ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
            if (interiors.Get(local) == 0)
            {
                divergences[index] = 0.0f;
                return;
            }
            std::array<float, AxisCount> flowsIn{};
            std::array<float, AxisCount> flowsOut{};
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                // An interior cell has a neighbor on every side
                flowsIn[axis] = GetOpenShareToBefore(solidShares, local, axis) * *velocities[axis].TryGetBefore(local, axis);
                flowsOut[axis] = GetOpenShareToNext(solidShares, local, axis) * velocities[axis].Get(local);
            }
            divergences[index] = wind::GetDivergence(flowsOut, flowsIn, cellSize);
        });
    }
}

void Wind::SolvePressures()
{
    const float cellSize = static_cast<float>(Desc.Space.CellSize);
    for (int32_t iteration = 0; iteration < Desc.PressureIterations; ++iteration)
    {
        for (int32_t i = 0; i < Pressures.GetChunkCount(); ++i)
        {
            const core::ChunkCoord chunk = Pressures.GetChunkCoord(i);
            const ChunkReader<std::uint8_t> interiors(Interiors, chunk);
            const ChunkReader<float> pressures(Pressures, chunk);
            const ChunkReader<float> solidShares(SolidShares, chunk);
            const std::span<const float> divergences = Divergences.GetChunkData(i);
            const std::span<float> nextPressures = NextPressures.GetChunkData(i);
            ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
                if (interiors.Get(local) == 0)
                {
                    nextPressures[index] = 0.0f;
                    return;
                }
                // An interior cell has a neighbor on every side.
                // The faces that hold the ambient wind are left out, and closed faces add nothing
                float openNeighborPressureSum = 0.0f;
                float openShareSum = 0.0f;
                for (int32_t axis = 0; axis < AxisCount; ++axis)
                {
                    const float ambientWind = AmbientWind[axis];
                    if (!wind::IsAmbientFace(*interiors.TryGetBefore(local, axis) != 0, true, ambientWind))
                    {
                        const float openShare = GetOpenShareToBefore(solidShares, local, axis);
                        openNeighborPressureSum += openShare * *pressures.TryGetBefore(local, axis);
                        openShareSum += openShare;
                    }
                    if (!wind::IsAmbientFace(true, *interiors.TryGetNext(local, axis) != 0, ambientWind))
                    {
                        const float openShare = GetOpenShareToNext(solidShares, local, axis);
                        openNeighborPressureSum += openShare * *pressures.TryGetNext(local, axis);
                        openShareSum += openShare;
                    }
                }
                // With no open face that the pressure changes (e.g. a solid cell), the pressure has nothing to do
                nextPressures[index] =
                    openShareSum > 0.0f ? wind::RelaxPressure(openNeighborPressureSum, openShareSum, divergences[index], cellSize) : 0.0f;
            });
        }
        std::swap(Pressures, NextPressures);
    }
}

void Wind::SubtractPressureGradients()
{
    const std::array<FloatGrid*, AxisCount> velocities{ &VelocitiesX, &VelocitiesY, &VelocitiesZ };
    const float cellSize = static_cast<float>(Desc.Space.CellSize);
    for (int32_t i = 0; i < Pressures.GetChunkCount(); ++i)
    {
        const core::ChunkCoord chunk = Pressures.GetChunkCoord(i);
        const ChunkReader<std::uint8_t> interiors(Interiors, chunk);
        const ChunkReader<float> pressures(Pressures, chunk);
        const ChunkReader<float> solidShares(SolidShares, chunk);
        ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
            const bool isInterior = interiors.Get(local) != 0;
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                const float* nextPressure = pressures.TryGetNext(local, axis);
                // The closed faces and the faces that hold the ambient wind are not changed (see SetFixedFaces)
                if (nextPressure == nullptr
                    || GetOpenShareToNext(solidShares, local, axis) <= 0.0f
                    || wind::IsAmbientFace(isInterior, *interiors.TryGetNext(local, axis) != 0, AmbientWind[axis]))
                {
                    continue;
                }
                velocities[axis]->GetChunkData(i)[index] -= (*nextPressure - pressures.Get(local)) / cellSize;
            }
        });
    }
}

void Wind::GetVelocities(int32_t index, std::span<WindVelocity> velocities) const
{
    const bool hasRightSize = velocities.size() == static_cast<std::size_t>(core::GetCellsPerChunk(Desc.Space));
    FUDO_ASSERT_MSG(hasRightSize, "velocities must have one element for each cell of a chunk");
    if (!hasRightSize)
    {
        return;
    }
    const core::ChunkCoord chunk = VelocitiesX.GetChunkCoord(index);
    const std::array<ChunkReader<float>, AxisCount> faces{
        ChunkReader<float>(VelocitiesX, chunk),
        ChunkReader<float>(VelocitiesY, chunk),
        ChunkReader<float>(VelocitiesZ, chunk),
    };
    const ChunkReader<float> solidShares(SolidShares, chunk);
    ForEachCell(Desc.Space, [&](std::size_t cell, const core::CellCoord& local) {
        std::array<float, AxisCount> centers{};
        for (int32_t axis = 0; axis < AxisCount; ++axis)
        {
            const float* before = faces[axis].TryGetBefore(local, axis);
            // No cell holds the face at the very edge. It is closed like the others if the cell is solid
            const float velocityIn = before != nullptr ? *before : (GetOpenShareToBefore(solidShares, local, axis) > 0.0f ? AmbientWind[axis] : 0.0f);
            centers[axis] = (velocityIn + faces[axis].Get(local)) / 2.0f;
        }
        velocities[cell] = WindVelocity{ centers[0], centers[1], centers[2] };
    });
}

WindVelocity Wind::FindVelocity(const core::WorldPos& pos) const
{
    return WindVelocity{
        SampleFaces(VelocitiesX, 0, pos, AmbientWind.X),
        SampleFaces(VelocitiesY, 1, pos, AmbientWind.Y),
        SampleFaces(VelocitiesZ, 2, pos, AmbientWind.Z),
    };
}
} // namespace fudo::sim
