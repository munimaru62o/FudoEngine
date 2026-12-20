// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/sim/wind/Wind.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <span>
#include <utility>
#include <variant>

#include "WindMath.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/space/BoxChunks.h"
#include "fudo/core/space/CellBox.h"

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

/** The bit of Wind::FanFaces for the face toward + along an axis. */
[[nodiscard]] constexpr std::uint8_t GetFanFaceBit(int32_t axis)
{
    return static_cast<std::uint8_t>(1u << axis);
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

/**
 * @class OpenShareReader
 * @brief Reads how open the faces of the cells of one chunk are (see Wind::SetObstacles).
 */
class OpenShareReader
{
  public:
    /** @param openShares The open shares of the faces toward +X, +Y and +Z. */
    OpenShareReader(const FloatGrid& solidShares, const std::array<const FloatGrid*, AxisCount>& openShares, const core::ChunkCoord& chunk)
        : SolidShares(solidShares, chunk)
        , OpenShares{
            ChunkReader<float>(*openShares[0], chunk),
            ChunkReader<float>(*openShares[1], chunk),
            ChunkReader<float>(*openShares[2], chunk),
        }
    {
    }

  public:
    /**
     * The face toward - along an axis, which belongs to the cell before it.
     * At the edge of the wind no cell holds it, so it is as open as the cell leaves it.
     */
    [[nodiscard]] float ToBefore(const core::CellCoord& local, int32_t axis) const
    {
        const float* before = OpenShares[axis].TryGetBefore(local, axis);
        return before != nullptr ? *before : wind::GetEdgeFaceOpenShare(SolidShares.Get(local));
    }

    [[nodiscard]] float ToNext(const core::CellCoord& local, int32_t axis) const { return OpenShares[axis].Get(local); }

  private:
    ChunkReader<float> SolidShares;
    std::array<ChunkReader<float>, AxisCount> OpenShares;
};

/**
 * @struct FaceObstacles
 * @brief What FaceSampler needs to read the average velocity over each face of one axis. Both nullptr to read the velocities as they are kept.
 */
struct FaceObstacles
{
    /** How open the faces toward + along the axis are (see Wind::SetObstacles), with the same chunks as the velocities. */
    const FloatGrid* OpenShares = nullptr;

    /** How solid the cells are, for the faces at the edge of the wind that no cell holds. */
    const FloatGrid* SolidShares = nullptr;
};

/**
 * @class FaceSampler
 * @brief Reads the velocity along one axis at any position, blended from the faces of that axis around it.
 *
 * With obstacles, it reads each face times how open it is: the average velocity over the whole face, as Wind gives the wind to its users.
 * A face at the edge of the wind that no cell holds then has the outside velocity, as open as the cell beyond it leaves it.
 * Without them, it reads the velocities as they are kept (through the open part of each face), as the steps use them.
 *
 * It remembers the last chunk it looked up (and whether it exists).
 * The positions read one after another are usually in the same chunk, so the chunk is not looked up again for each corner.
 *
 * @warning Keeps references to the grids. They must outlive the sampler, and must not get or lose chunks while it is used.
 */
class FaceSampler
{
  private:
    /**
     * @struct ChunkFaces
     * @brief The faces of one chunk: their velocities, and how open they are if the sampler reads the average over each face.
     */
    struct ChunkFaces
    {
        /** In the order of LocalToIndex. Empty if the chunk does not exist. */
        std::span<const float> Velocities;

        /** The same for the open shares. Empty if the sampler has none. */
        std::span<const float> OpenShares;

        [[nodiscard]] bool IsEmpty() const { return Velocities.empty(); }

        /** The velocity of a face, times how open it is if there are open shares. The chunk must exist. */
        [[nodiscard]] float Read(std::size_t index) const { return !OpenShares.empty() ? Velocities[index] * OpenShares[index] : Velocities[index]; }
    };

  public:
    /**
     * @param axis The axis of the faces of grid (0 for X).
     * @param outside The velocity outside the chunks of the wind (the ambient wind along the axis).
     * @param obstacles The obstacles of the faces of grid, or none to read the velocities as they are kept.
     */
    FaceSampler(const FloatGrid& grid, int32_t axis, float outside, const FaceObstacles& obstacles)
        : Grid(grid)
        , Obstacles(obstacles)
        , Space(grid.GetSpace())
        , Axis(axis)
        , Outside(outside)
    {
        FUDO_ASSERT_MSG((obstacles.OpenShares == nullptr) == (obstacles.SolidShares == nullptr), "set both obstacle grids, or neither");
    }

  public:
    /** The velocity at a position. Outside the chunks, even right next to them, it is the outside velocity. */
    [[nodiscard]] float Sample(const core::WorldPos& pos)
    {
        // Outside the chunks the wind is the ambient one, even right next to them, where faces of a chunk are among the corners.
        // TryWorldToCell fails for NaN and for positions outside the range of cell coordinates too
        const core::Result<core::CellCoord> cell = core::TryWorldToCell(Space, pos);
        if (cell.HasError() || FindChunk(core::CellToChunk(Space, *cell)).IsEmpty())
        {
            return Outside;
        }
        // Beyond this many cells from 0 a position is outside the range of cell coordinates, and has no chunk
        constexpr double MaxCellDistance = 4.0e9;
        std::array<int64_t, AxisCount> firsts{};
        std::array<float, AxisCount> fractions{};
        for (int32_t d = 0; d < AxisCount; ++d)
        {
            // The faces of the axis are on the side toward + of their cells along it, and at the centers along the other axes
            const double faceOffset = d == Axis ? 1.0 : 0.5;
            const double position = pos[d] / Space.CellSize - faceOffset;
            // Written so that NaN is outside too
            if (!(std::abs(position) < MaxCellDistance))
            {
                return Outside;
            }
            const double first = std::floor(position);
            firsts[d] = static_cast<int64_t>(first);
            fractions[d] = static_cast<float>(position - first);
        }
        return Blend(firsts, fractions);
    }

    /**
     * The same as Sample at the center of the face of a cell toward + along faceAxis, which must not be the axis of the sampler,
     * without working out the cell and the corners from a position.
     * The corners are the faces of the cell and of the cell beyond that face, and of the two cells before them along the axis of the sampler.
     */
    [[nodiscard]] float SampleAtFace(const core::CellCoord& cell, int32_t faceAxis)
    {
        FUDO_ASSERT(faceAxis != Axis);
        // Sample finds the cell beyond the face for its position, and gives the outside velocity if that cell is in no chunk
        const int64_t beyond = int64_t{ cell[faceAxis] } + 1;
        if (!IsInInt32Range(beyond))
        {
            return Outside;
        }
        core::CellCoord beyondCell = cell;
        beyondCell[faceAxis] = static_cast<int32_t>(beyond);
        if (FindChunk(core::CellToChunk(Space, beyondCell)).IsEmpty())
        {
            return Outside;
        }
        // Half way between the cell and the one beyond along faceAxis, half way between the faces before and of the cell
        // along the axis of the sampler, and right at the cell along the third axis
        std::array<int64_t, AxisCount> firsts{};
        std::array<float, AxisCount> fractions{};
        for (int32_t d = 0; d < AxisCount; ++d)
        {
            firsts[d] = int64_t{ cell[d] } - (d == Axis ? 1 : 0);
            fractions[d] = d == Axis || d == faceAxis ? 0.5f : 0.0f;
        }
        return Blend(firsts, fractions);
    }

  private:
    /** Blends the 8 faces from firsts to one past them on each axis, the ones in no chunk with the outside velocity (see ReadOutside). */
    [[nodiscard]] float Blend(const std::array<int64_t, AxisCount>& firsts, const std::array<float, AxisCount>& fractions)
    {
        std::array<float, 8> corners{};
        if (TryReadCornersInOneChunk(firsts, corners))
        {
            return wind::BlendCorners(corners, fractions[0], fractions[1], fractions[2]);
        }
        for (std::size_t i = 0; i < corners.size(); ++i)
        {
            // In the order of BlendCorners: along X first, then Y, then Z
            const int64_t x = firsts[0] + static_cast<int64_t>(i & 1);
            const int64_t y = firsts[1] + static_cast<int64_t>((i >> 1) & 1);
            const int64_t z = firsts[2] + static_cast<int64_t>((i >> 2) & 1);
            corners[i] = Read(std::array<int64_t, AxisCount>{ x, y, z });
        }
        return wind::BlendCorners(corners, fractions[0], fractions[1], fractions[2]);
    }

    /**
     * Reads the 8 faces from firsts to one past them on each axis, in the order of BlendCorners, if they are all in one chunk that exists,
     * straight from the array of the chunk. Returns false (and reads nothing) otherwise, e.g. across the side of a chunk.
     * Most corners are inside one chunk, and working out the chunk and the index of each corner again costs more than the blend.
     */
    [[nodiscard]] bool TryReadCornersInOneChunk(const std::array<int64_t, AxisCount>& firsts, std::array<float, 8>& corners)
    {
        if (!IsInInt32Range(firsts[0]) || !IsInInt32Range(firsts[1]) || !IsInInt32Range(firsts[2]))
        {
            return false;
        }
        const core::CellCoord first{ static_cast<int32_t>(firsts[0]), static_cast<int32_t>(firsts[1]), static_cast<int32_t>(firsts[2]) };
        const core::CellCoord local = core::CellToLocal(Space, first);
        const int32_t lastLocal = core::GetChunkSizeInCells(Space) - 1;
        if (local.X >= lastLocal || local.Y >= lastLocal || local.Z >= lastLocal)
        {
            return false;
        }
        const ChunkFaces chunk = FindChunk(core::CellToChunk(Space, first));
        if (chunk.IsEmpty())
        {
            return false;
        }
        // One past along each axis, in the order of LocalToIndex
        const std::size_t base = static_cast<std::size_t>(core::LocalToIndex(Space, local));
        const std::size_t nextY = static_cast<std::size_t>(lastLocal) + 1;
        const std::size_t nextZ = nextY * nextY;
        for (std::size_t i = 0; i < corners.size(); ++i)
        {
            corners[i] = chunk.Read(base + (i & 1) + ((i >> 1) & 1) * nextY + ((i >> 2) & 1) * nextZ);
        }
        return true;
    }

    /** The velocity of the face of a cell, in int64_t since it can be one past int32_t, or the one of ReadOutside if the cell is in no chunk. */
    [[nodiscard]] float Read(const std::array<int64_t, AxisCount>& cell)
    {
        if (IsInInt32Range(cell[0]) && IsInInt32Range(cell[1]) && IsInInt32Range(cell[2]))
        {
            const core::CellCoord inRange{ static_cast<int32_t>(cell[0]), static_cast<int32_t>(cell[1]), static_cast<int32_t>(cell[2]) };
            if (const ChunkFaces chunk = FindChunk(core::CellToChunk(Space, inRange)); !chunk.IsEmpty())
            {
                return chunk.Read(static_cast<std::size_t>(core::LocalToIndex(Space, core::CellToLocal(Space, inRange))));
            }
        }
        return ReadOutside(cell);
    }

    /**
     * The velocity of the face of a cell that is in no chunk: the outside velocity.
     * With obstacles, if the cell beyond the face along the axis is in a chunk, the face is at the edge of the wind and no cell holds it,
     * so it is as open as that cell leaves it.
     */
    [[nodiscard]] float ReadOutside(const std::array<int64_t, AxisCount>& cell) const
    {
        if (Obstacles.SolidShares == nullptr)
        {
            return Outside;
        }
        std::array<int64_t, AxisCount> beyond = cell;
        ++beyond[Axis];
        if (!IsInInt32Range(beyond[0]) || !IsInInt32Range(beyond[1]) || !IsInInt32Range(beyond[2]))
        {
            return Outside;
        }
        const float* solidShare = Obstacles.SolidShares->TryGet(
            core::CellCoord{ static_cast<int32_t>(beyond[0]), static_cast<int32_t>(beyond[1]), static_cast<int32_t>(beyond[2]) });
        return solidShare != nullptr ? Outside * wind::GetEdgeFaceOpenShare(*solidShare) : Outside;
    }

    /** The faces of a chunk, empty if it does not exist. Looked up only if it is not the last chunk. */
    [[nodiscard]] ChunkFaces FindChunk(const core::ChunkCoord& chunk)
    {
        if (!HasLastChunk || chunk != LastChunk)
        {
            LastChunk = chunk;
            LastChunkFaces = ChunkFaces{
                Grid.FindChunkData(chunk),
                Obstacles.OpenShares != nullptr ? Obstacles.OpenShares->FindChunkData(chunk) : std::span<const float>{},
            };
            HasLastChunk = true;
        }
        return LastChunkFaces;
    }

  private:
    const FloatGrid& Grid;

    FaceObstacles Obstacles;

    core::GridSpace Space;
    int32_t Axis;
    float Outside;

    // The last chunk looked up, and its faces. Valid only if HasLastChunk

    core::ChunkCoord LastChunk{};
    ChunkFaces LastChunkFaces;
    bool HasLastChunk = false;
};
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
    , PressureWeights(desc.Space)
    , SolidShares(desc.Space)
    , OpenSharesX(desc.Space)
    , OpenSharesY(desc.Space)
    , OpenSharesZ(desc.Space)
    , Interiors(desc.Space)
    , FanFaces(desc.Space)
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
    PressureWeights.CreateChunk(chunk, CellPressureWeights{});
    SolidShares.CreateChunk(chunk, 0.0f);
    OpenSharesX.CreateChunk(chunk, 1.0f);
    OpenSharesY.CreateChunk(chunk, 1.0f);
    OpenSharesZ.CreateChunk(chunk, 1.0f);
    Interiors.CreateChunk(chunk, std::uint8_t{ 0 });
    FanFaces.CreateChunk(chunk, std::uint8_t{ 0 });
    HasNewChunks = true;
    // A fan at the side of the new chunk may now hold a face of a cell in it
    AreFanFacesStale = true;
    ++Revision;
    return core::MakeSuccess();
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
    bool isInChunks = true;
    core::ForEachChunkInBox(
        Desc.Space, cells, [&](const core::ChunkCoord& chunk, const core::CellBox&) { isInChunks = isInChunks && SolidShares.HasChunk(chunk); });
    if (!isInChunks)
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "a cell of the box of obstacles is in no chunk of the wind");
    }

    // The obstacles are along X first, then Y, then Z over the whole box, so a row of a chunk starts at its offset in the box.
    // In int64_t, since the offsets of a box that reaches far from 0 do not fit in int32_t, though the box has few cells
    const int64_t boxSizeX = int64_t{ cells.Max.X } - cells.Min.X + 1;
    const int64_t boxSizeY = int64_t{ cells.Max.Y } - cells.Min.Y + 1;
    core::ForEachChunkInBox(Desc.Space, cells, [&](const core::ChunkCoord& chunk, const core::CellBox& local) {
        const std::span<float> solidShares = SolidShares.FindChunkData(chunk);
        const std::array<std::span<float>, AxisCount> openShares{
            OpenSharesX.FindChunkData(chunk),
            OpenSharesY.FindChunkData(chunk),
            OpenSharesZ.FindChunkData(chunk),
        };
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
                    const WindObstacle& obstacle = obstacles[from];
                    solidShares[to] = obstacle.SolidShare;
                    for (int32_t axis = 0; axis < AxisCount; ++axis)
                    {
                        const float openShare = obstacle.NextOpenShares[axis];
                        openShares[axis][to] = openShare >= MinOpenShare ? openShare : 0.0f;
                    }
                }
            }
        }
    });
    ++Revision;
    return core::MakeSuccess();
}

core::ValidationResult Wind::Enqueue(const WindCommand& command)
{
    const auto validate = [this]<class T>(const T& typed) -> core::ValidationResult {
        if constexpr (std::same_as<T, SetAmbientWindCommand>)
        {
            if (!IsWithinMaxSpeed(typed.Wind))
            {
                return core::MakeError(core::ErrorCode::InvalidArgument, "each component of SetAmbientWindCommand::Wind must be within MaxWindSpeed");
            }
        }
        else if constexpr (std::same_as<T, SetWindFanCommand>)
        {
            if (!IsWithinMaxSpeed(typed.Wind))
            {
                return core::MakeError(core::ErrorCode::InvalidArgument, "each component of SetWindFanCommand::Wind must be within MaxWindSpeed");
            }
            if (const core::Result<core::CellBox> cells = FindCells(typed.Min, typed.Max); cells.HasError())
            {
                return core::Unexpected{ cells.GetError() };
            }
        }
        else
        {
            static_assert(std::same_as<T, RemoveWindFanCommand>);
        }
        return core::MakeSuccess();
    };
    if (const core::ValidationResult valid = std::visit(validate, command); valid.HasError())
    {
        return valid;
    }
    Commands.Push(command);
    return core::MakeSuccess();
}

core::Result<core::CellBox> Wind::FindCells(const core::WorldPos& min, const core::WorldPos& max) const
{
    const core::Result<core::CellBox> cells = core::WorldBoxToCells(Desc.Space, min, max);
    if (cells.HasError())
    {
        return cells;
    }
    if (core::IsEmpty(*cells))
    {
        return core::MakeError(core::ErrorCode::InvalidArgument, "the box has no cell center inside");
    }
    if (!VelocitiesX.HasChunksOver(*cells))
    {
        return core::MakeError(core::ErrorCode::OutOfRange, "a cell of the box is in no wind chunk");
    }
    return cells;
}

void Wind::Step()
{
    UpdateInteriors();
    ApplyCommands();
    UpdateFanFaces();
    {
        const core::ProfileScope scope(Profiler, "Fudo Wind Advect");
        Advect();
    }
    {
        const core::ProfileScope scope(Profiler, "Fudo Wind Divergences");
        SetFixedFaces();
        SetFanVelocities();
        UpdateDivergences();
        UpdatePressureWeights();
    }
    {
        const core::ProfileScope scope(Profiler, "Fudo Wind Pressure");
        SolvePressures();
    }
    {
        const core::ProfileScope scope(Profiler, "Fudo Wind Velocities");
        SubtractPressureGradients();
    }
    ++Revision;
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
    // Enqueue checked each command, and chunks are never removed, so the checks still hold
    const auto apply = [this]<class T>(const T& command) {
        if constexpr (std::same_as<T, SetAmbientWindCommand>)
        {
            AmbientWind = command.Wind;
        }
        else if constexpr (std::same_as<T, SetWindFanCommand>)
        {
            FansById.insert_or_assign(command.Id, PlacedFan{ *FindCells(command.Min, command.Max), command.Wind });
            AreFanFacesStale = true;
        }
        else
        {
            static_assert(std::same_as<T, RemoveWindFanCommand>);
            if (FansById.erase(command.Id) > 0)
            {
                AreFanFacesStale = true;
            }
        }
    };
    Commands.ConsumeAll([&apply](const WindCommand& command) { std::visit(apply, command); });
}

void Wind::UpdateFanFaces()
{
    if (!AreFanFacesStale)
    {
        return;
    }
    AreFanFacesStale = false;
    for (int32_t i = 0; i < FanFaces.GetChunkCount(); ++i)
    {
        const std::span<std::uint8_t> faces = FanFaces.GetChunkData(i);
        std::fill(faces.begin(), faces.end(), std::uint8_t{ 0 });
    }
    constexpr std::uint8_t AllFaces = GetFanFaceBit(0) | GetFanFaceBit(1) | GetFanFaceBit(2);
    for (const auto& entry : FansById)
    {
        const core::CellBox& box = entry.second.Cells;
        core::ForEachChunkInBox(Desc.Space, box, [&](const core::ChunkCoord& chunk, const core::CellBox& local) {
            const std::span<std::uint8_t> faces = FanFaces.FindChunkData(chunk);
            const core::CellCoord origin = core::ChunkToCell(Desc.Space, chunk);
            core::ForEachCellInBox(local, [&](const core::CellCoord& cellInChunk) {
                // Every face of a cell of the box: its own faces toward +, and the faces toward - that the cells before it hold
                faces[static_cast<std::size_t>(core::LocalToIndex(Desc.Space, cellInChunk))] |= AllFaces;
                const core::CellCoord cell = origin + cellInChunk;
                for (int32_t axis = 0; axis < AxisCount; ++axis)
                {
                    // The cells before the others are in the box, and already hold all of their faces
                    if (cell[axis] != box.Min[axis] || !IsInInt32Range(int64_t{ cell[axis] } - 1))
                    {
                        continue;
                    }
                    core::CellCoord before = cell;
                    --before[axis];
                    if (std::uint8_t* beforeFaces = FanFaces.TryGet(before); beforeFaces != nullptr)
                    {
                        *beforeFaces |= GetFanFaceBit(axis);
                    }
                }
            });
        });
    }
}

void Wind::Advect()
{
    const std::array<const FloatGrid*, AxisCount> velocities{ &VelocitiesX, &VelocitiesY, &VelocitiesZ };
    const std::array<FloatGrid*, AxisCount> advectedVelocities{ &AdvectedVelocitiesX, &AdvectedVelocitiesY, &AdvectedVelocitiesZ };
    const double halfCell = Desc.Space.CellSize / 2.0;
    // The steps carry the velocities as they are kept, through the open part of each face
    std::array<FaceSampler, AxisCount> samplers{
        FaceSampler(VelocitiesX, 0, AmbientWind.X, FaceObstacles{}),
        FaceSampler(VelocitiesY, 1, AmbientWind.Y, FaceObstacles{}),
        FaceSampler(VelocitiesZ, 2, AmbientWind.Z, FaceObstacles{}),
    };
    for (int32_t i = 0; i < VelocitiesX.GetChunkCount(); ++i)
    {
        const core::CellCoord origin = core::ChunkToCell(Desc.Space, VelocitiesX.GetChunkCoord(i));
        ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
            const core::CellCoord cell = origin + local;
            const core::WorldPos center = core::CellToWorldCenter(Desc.Space, cell);
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                core::WorldPos face = center;
                face[axis] += halfCell;
                // The wind at the face: its own velocity along the axis, and the others blended from the faces around it
                std::array<double, AxisCount> wind{};
                for (int32_t d = 0; d < AxisCount; ++d)
                {
                    wind[d] = d == axis ? velocities[axis]->GetChunkData(i)[index] : samplers[d].SampleAtFace(cell, axis);
                }
                // Where the air at the face was one step ago. Beyond the chunks, the ambient wind blows in
                const core::WorldPos from{
                    face.X - wind[0] * Desc.StepSeconds,
                    face.Y - wind[1] * Desc.StepSeconds,
                    face.Z - wind[2] * Desc.StepSeconds,
                };
                advectedVelocities[axis]->GetChunkData(i)[index] = samplers[axis].Sample(from);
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
        const OpenShareReader openShares(SolidShares, { &OpenSharesX, &OpenSharesY, &OpenSharesZ }, chunk);
        ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
            const bool isInterior = interiors.Get(local) != 0;
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                const std::uint8_t* next = interiors.TryGetNext(local, axis);
                const float ambientWind = AmbientWind[axis];
                // A closed face has no wind, even where the ambient wind would blow
                if (openShares.ToNext(local, axis) <= 0.0f)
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

void Wind::SetFanVelocities()
{
    const std::array<FloatGrid*, AxisCount> velocities{ &VelocitiesX, &VelocitiesY, &VelocitiesZ };
    const std::array<const FloatGrid*, AxisCount> openShares{ &OpenSharesX, &OpenSharesY, &OpenSharesZ };
    // In the order of the Ids, so where fans overlap, the one with the larger Id wins
    for (const auto& entry : FansById)
    {
        const PlacedFan& fan = entry.second;
        core::ForEachChunkInBox(Desc.Space, fan.Cells, [&](const core::ChunkCoord& chunk, const core::CellBox& local) {
            const core::CellCoord origin = core::ChunkToCell(Desc.Space, chunk);
            core::ForEachCellInBox(local, [&](const core::CellCoord& cellInChunk) {
                const std::size_t index = static_cast<std::size_t>(core::LocalToIndex(Desc.Space, cellInChunk));
                const core::CellCoord cell = origin + cellInChunk;
                for (int32_t axis = 0; axis < AxisCount; ++axis)
                {
                    // A closed face stays closed (see SetFixedFaces)
                    if (openShares[axis]->FindChunkData(chunk)[index] > 0.0f)
                    {
                        velocities[axis]->FindChunkData(chunk)[index] = fan.Wind[axis];
                    }
                    // The face toward - of the cells at the side of the box, held by the cell before it (see UpdateFanFaces)
                    if (cell[axis] != fan.Cells.Min[axis] || !IsInInt32Range(int64_t{ cell[axis] } - 1))
                    {
                        continue;
                    }
                    core::CellCoord before = cell;
                    --before[axis];
                    const float* beforeOpenShare = openShares[axis]->TryGet(before);
                    if (beforeOpenShare != nullptr && *beforeOpenShare > 0.0f)
                    {
                        *velocities[axis]->TryGet(before) = fan.Wind[axis];
                    }
                }
            });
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
        const OpenShareReader openShares(SolidShares, { &OpenSharesX, &OpenSharesY, &OpenSharesZ }, chunk);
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
                flowsIn[axis] = openShares.ToBefore(local, axis) * *velocities[axis].TryGetBefore(local, axis);
                flowsOut[axis] = openShares.ToNext(local, axis) * velocities[axis].Get(local);
            }
            divergences[index] = wind::GetDivergence(flowsOut, flowsIn, cellSize);
        });
    }
}

void Wind::UpdatePressureWeights()
{
    for (int32_t i = 0; i < PressureWeights.GetChunkCount(); ++i)
    {
        const core::ChunkCoord chunk = PressureWeights.GetChunkCoord(i);
        const ChunkReader<std::uint8_t> interiors(Interiors, chunk);
        const ChunkReader<std::uint8_t> fanFaces(FanFaces, chunk);
        const OpenShareReader openShares(SolidShares, { &OpenSharesX, &OpenSharesY, &OpenSharesZ }, chunk);
        const std::span<CellPressureWeights> weights = PressureWeights.GetChunkData(i);
        ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
            CellPressureWeights cellWeights{};
            if (interiors.Get(local) != 0)
            {
                // An interior cell has a neighbor on every side.
                // The faces that hold the ambient wind or a fan are left out, and closed faces add nothing
                for (int32_t axis = 0; axis < AxisCount; ++axis)
                {
                    const float ambientWind = AmbientWind[axis];
                    const std::uint8_t bit = GetFanFaceBit(axis);
                    if (!wind::IsAmbientFace(*interiors.TryGetBefore(local, axis) != 0, true, ambientWind)
                        && (*fanFaces.TryGetBefore(local, axis) & bit) == 0)
                    {
                        cellWeights.Befores[axis] = openShares.ToBefore(local, axis);
                    }
                    if (!wind::IsAmbientFace(true, *interiors.TryGetNext(local, axis) != 0, ambientWind) && (fanFaces.Get(local) & bit) == 0)
                    {
                        cellWeights.Nexts[axis] = openShares.ToNext(local, axis);
                    }
                    cellWeights.Sum += cellWeights.Befores[axis] + cellWeights.Nexts[axis];
                }
            }
            weights[index] = cellWeights;
        });
    }
}

void Wind::SolvePressures()
{
    // Red-black Gauss-Seidel: the cells are split like a checkerboard by their coordinates,
    // and each half is refined from the pressures of the other half, the ones refined just before included.
    // It gets as close to even as Jacobi iterations do in about half as many iterations,
    // and the result does not depend on the order of the chunks, since no two cells of one half are neighbors
    const float cellSize = static_cast<float>(Desc.Space.CellSize);
    for (int32_t iteration = 0; iteration < Desc.PressureIterations; ++iteration)
    {
        for (int32_t parity = 0; parity < 2; ++parity)
        {
            for (int32_t i = 0; i < Pressures.GetChunkCount(); ++i)
            {
                const core::ChunkCoord chunk = Pressures.GetChunkCoord(i);
                const core::CellCoord origin = core::ChunkToCell(Desc.Space, chunk);
                // Reads the same values that are written below, the neighbors in the other half only
                const ChunkReader<float> pressures(Pressures, chunk);
                const std::span<const CellPressureWeights> weights = PressureWeights.GetChunkData(i);
                const std::span<const float> divergences = Divergences.GetChunkData(i);
                const std::span<float> refinedPressures = Pressures.GetChunkData(i);
                ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
                    const core::CellCoord cell = origin + local;
                    // The bitwise and keeps the parity right for negative coordinates too
                    if (((cell.X ^ cell.Y ^ cell.Z) & 1) != parity)
                    {
                        return;
                    }
                    const CellPressureWeights& cellWeights = weights[index];
                    // With no open face that the pressure changes (e.g. a solid cell, or the edge of the wind),
                    // the pressure has nothing to do
                    if (cellWeights.Sum <= 0.0f)
                    {
                        refinedPressures[index] = 0.0f;
                        return;
                    }
                    float openNeighborPressureSum = 0.0f;
                    for (int32_t axis = 0; axis < AxisCount; ++axis)
                    {
                        // Only an interior cell has weights, and it has a neighbor on every side
                        if (cellWeights.Befores[axis] > 0.0f)
                        {
                            openNeighborPressureSum += cellWeights.Befores[axis] * *pressures.TryGetBefore(local, axis);
                        }
                        if (cellWeights.Nexts[axis] > 0.0f)
                        {
                            openNeighborPressureSum += cellWeights.Nexts[axis] * *pressures.TryGetNext(local, axis);
                        }
                    }
                    refinedPressures[index] = wind::RelaxPressure(openNeighborPressureSum, cellWeights.Sum, divergences[index], cellSize);
                });
            }
        }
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
        const OpenShareReader openShares(SolidShares, { &OpenSharesX, &OpenSharesY, &OpenSharesZ }, chunk);
        const std::span<const std::uint8_t> fanFaces = FanFaces.GetChunkData(i);
        ForEachCell(Desc.Space, [&](std::size_t index, const core::CellCoord& local) {
            const bool isInterior = interiors.Get(local) != 0;
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                const float* nextPressure = pressures.TryGetNext(local, axis);
                // The closed faces and the faces that hold the ambient wind or a fan are not changed (see SetFixedFaces, SetFanVelocities)
                if (nextPressure == nullptr
                    || openShares.ToNext(local, axis) <= 0.0f
                    || (fanFaces[index] & GetFanFaceBit(axis)) != 0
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
    const OpenShareReader openShares(SolidShares, { &OpenSharesX, &OpenSharesY, &OpenSharesZ }, chunk);
    ForEachCell(Desc.Space, [&](std::size_t cell, const core::CellCoord& local) {
        std::array<float, AxisCount> centers{};
        for (int32_t axis = 0; axis < AxisCount; ++axis)
        {
            const float* before = faces[axis].TryGetBefore(local, axis);
            // No cell holds the face at the very edge, so it has the ambient wind
            const float velocityIn = openShares.ToBefore(local, axis) * (before != nullptr ? *before : AmbientWind[axis]);
            const float velocityOut = openShares.ToNext(local, axis) * faces[axis].Get(local);
            centers[axis] = (velocityIn + velocityOut) / 2.0f;
        }
        velocities[cell] = WindVelocity{ centers[0], centers[1], centers[2] };
    });
}

const float* Wind::TryGetNextOpenShare(const core::CellCoord& cell, int32_t axis) const
{
    const bool isAxis = axis >= 0 && axis < AxisCount;
    FUDO_ASSERT_MSG(isAxis, "the axis must be X, Y or Z");
    if (!isAxis)
    {
        return nullptr;
    }
    const std::array<const FloatGrid*, AxisCount> openShares{ &OpenSharesX, &OpenSharesY, &OpenSharesZ };
    return openShares[axis]->TryGet(cell);
}

WindVelocity Wind::FindVelocity(const core::WorldPos& pos) const
{
    // The faces around a solid cell include faces of open cells next to it, so it is checked apart
    if (const core::Result<core::CellCoord> cell = core::TryWorldToCell(Desc.Space, pos); cell.HasValue())
    {
        if (const float* solidShare = SolidShares.TryGet(*cell); solidShare != nullptr && *solidShare >= 1.0f)
        {
            return WindVelocity{};
        }
    }
    return WindVelocity{
        FaceSampler(VelocitiesX, 0, AmbientWind.X, FaceObstacles{ &OpenSharesX, &SolidShares }).Sample(pos),
        FaceSampler(VelocitiesY, 1, AmbientWind.Y, FaceObstacles{ &OpenSharesY, &SolidShares }).Sample(pos),
        FaceSampler(VelocitiesZ, 2, AmbientWind.Z, FaceObstacles{ &OpenSharesZ, &SolidShares }).Sample(pos),
    };
}
} // namespace fudo::sim
