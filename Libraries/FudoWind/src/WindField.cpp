// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "WindField.h"

#include <algorithm>
#include <utility>

#include "WindFaceBlend.h"
#include "WindMath.h"
#include "fudo/core/base/Result.h"

namespace fudo::wind
{
namespace
{
/** Halfway between two velocities. */
[[nodiscard]] float Mix(float a, float b)
{
    return a + (b - a) * 0.5f;
}
} // namespace

WindField::WindField(const core::GridSpace& space, const core::CellBox& cells, const WindVelocity& ambientWind)
    : Space(space)
    , Layout(cells)
    , AmbientWind(ambientWind)
{
    const std::size_t cellCount = static_cast<std::size_t>(Layout.GetCellCount());
    for (std::size_t axis = 0; axis < AxisCount; ++axis)
    {
        Velocities[axis].assign(cellCount, ambientWind[static_cast<int32_t>(axis)]);
        AdvectedVelocities[axis].assign(cellCount, 0.0f);
        OpenShares[axis].assign(cellCount, 1.0f);
        FreeShares[axis].assign(cellCount, 0.0f);
    }
    SolidShares.assign(cellCount, 0.0f);
    FreeShareSums.assign(cellCount, 0.0f);
    Divergences.assign(cellCount, 0.0f);
    Pressures.assign(cellCount, 0.0f);
}

void WindField::SetObstacles(const core::CellBox& cells, std::span<const WindObstacle> obstacles)
{
    std::size_t next = 0;
    core::ForEachCellInBox(cells, [&](const core::CellCoord& cell) {
        const WindObstacle& obstacle = obstacles[next];
        ++next;
        const std::size_t index = Layout.ToIndex(Layout.ToLocal(cell));
        SolidShares[index] = obstacle.SolidShare;
        for (std::size_t axis = 0; axis < AxisCount; ++axis)
        {
            const float openShare = obstacle.NextOpenShares[axis];
            OpenShares[axis][index] = openShare >= MinWindOpenShare ? openShare : 0.0f;
        }
    });
}

void WindField::UpdateFreeFaces()
{
    for (int32_t z = 0; z < Layout.GetSizes().Z; ++z)
    {
        UpdateFreeFacesOfLayer(z);
    }
    for (int32_t z = 1; z < Layout.GetSizes().Z - 1; ++z)
    {
        UpdateFreeShareSumsOfLayer(z);
    }
}

void WindField::UpdateFreeFacesOfLayer(int32_t z)
{
    const core::CellCoord sizes = Layout.GetSizes();
    std::size_t index = Layout.ToIndex(core::CellCoord{ 0, 0, z });
    for (int32_t y = 0; y < sizes.Y; ++y)
    {
        for (int32_t x = 0; x < sizes.X; ++x, ++index)
        {
            const core::CellCoord local{ x, y, z };
            const bool isInside = IsInside(local);
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                core::CellCoord next = local;
                ++next[axis];
                const std::size_t axisIndex = static_cast<std::size_t>(axis);
                FreeShares[axisIndex][index] = IsAmbientFace(isInside, IsInside(next), AmbientWind[axis]) ? 0.0f : OpenShares[axisIndex][index];
            }
        }
    }
}

void WindField::UpdateFreeShareSumsOfLayer(int32_t z)
{
    const core::CellCoord sizes = Layout.GetSizes();
    for (int32_t y = 1; y < sizes.Y - 1; ++y)
    {
        std::size_t index = Layout.ToIndex(core::CellCoord{ 0, y, z }) + 1;
        for (int32_t x = 1; x < sizes.X - 1; ++x, ++index)
        {
            float sum = 0.0f;
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                const std::vector<float>& freeShares = FreeShares[static_cast<std::size_t>(axis)];
                sum += freeShares[index - Layout.GetStride(axis)] + freeShares[index];
            }
            FreeShareSums[index] = sum;
        }
    }
}

void WindField::Advect(double stepSeconds)
{
    for (int32_t axis = 0; axis < AxisCount; ++axis)
    {
        for (int32_t z = 0; z < Layout.GetSizes().Z; ++z)
        {
            AdvectLayer(z, axis, stepSeconds);
        }
    }
    std::swap(Velocities, AdvectedVelocities);
}

void WindField::AdvectLayer(int32_t z, int32_t axis, double stepSeconds)
{
    const core::CellCoord sizes = Layout.GetSizes();
    const double halfCell = Space.CellSize / 2.0;
    const std::size_t axisIndex = static_cast<std::size_t>(axis);
    const std::vector<float>& freeShares = FreeShares[axisIndex];
    std::vector<float>& advectedVelocities = AdvectedVelocities[axisIndex];
    std::size_t index = Layout.ToIndex(core::CellCoord{ 0, 0, z });
    for (int32_t y = 0; y < sizes.Y; ++y)
    {
        for (int32_t x = 0; x < sizes.X; ++x, ++index)
        {
            if (freeShares[index] <= 0.0f)
            {
                // Fixed: a closed face has no wind, even where the ambient wind would blow
                advectedVelocities[index] = OpenShares[axisIndex][index] > 0.0f ? AmbientWind[axis] : 0.0f;
                continue;
            }
            const core::CellCoord local{ x, y, z };
            // Where the air at the face was one step ago, from its own velocity along the axis, and the others blended from the faces around it.
            // Beyond the box, the ambient wind blows in
            core::WorldPos from = core::CellToWorldCenter(Space, Layout.GetCells().Min + local);
            from[axis] += halfCell;
            for (int32_t posAxis = 0; posAxis < AxisCount; ++posAxis)
            {
                const double velocity = posAxis == axis ? Velocities[axisIndex][index] : BlendAtFace(local, index, axis, posAxis);
                from[posAxis] -= velocity * stepSeconds;
            }
            advectedVelocities[index] = SampleVelocity(from, axis);
        }
    }
}

void WindField::Pull(const core::CellBox& cells, const WindVelocity& toward, float share)
{
    for (int32_t axis = 0; axis < AxisCount; ++axis)
    {
        // With the cells before the box along the axis, which hold the faces toward - of its first cells.
        // At the edge no cell holds them, and they keep the ambient wind like the other faces there
        core::CellBox faces{ Layout.ToLocal(cells.Min), Layout.ToLocal(cells.Max) };
        faces.Min[axis] = std::max(faces.Min[axis] - 1, 0);
        const std::vector<float>& freeShares = FreeShares[static_cast<std::size_t>(axis)];
        std::vector<float>& velocities = Velocities[static_cast<std::size_t>(axis)];
        core::ForEachCellInBox(faces, [&](const core::CellCoord& local) {
            const std::size_t index = Layout.ToIndex(local);
            if (freeShares[index] > 0.0f)
            {
                velocities[index] += (toward[axis] - velocities[index]) * share;
            }
        });
    }
}

void WindField::UpdateDivergences()
{
    for (int32_t z = 1; z < Layout.GetSizes().Z - 1; ++z)
    {
        UpdateDivergencesOfLayer(z);
    }
}

void WindField::UpdateDivergencesOfLayer(int32_t z)
{
    const core::CellCoord sizes = Layout.GetSizes();
    const float cellSize = static_cast<float>(Space.CellSize);
    for (int32_t y = 1; y < sizes.Y - 1; ++y)
    {
        std::size_t index = Layout.ToIndex(core::CellCoord{ 0, y, z }) + 1;
        for (int32_t x = 1; x < sizes.X - 1; ++x, ++index)
        {
            std::array<float, AxisCount> flowsIn{};
            std::array<float, AxisCount> flowsOut{};
            for (int32_t axis = 0; axis < AxisCount; ++axis)
            {
                flowsIn[static_cast<std::size_t>(axis)] = GetAverageVelocity(index - Layout.GetStride(axis), axis);
                flowsOut[static_cast<std::size_t>(axis)] = GetAverageVelocity(index, axis);
            }
            Divergences[index] = GetDivergence(flowsOut, flowsIn, cellSize);
        }
    }
}

void WindField::SolvePressures(int32_t iterations)
{
    // Red-black Gauss-Seidel: the cells are split like a checkerboard by their positions,
    // and each half is refined from the pressures of the other half, the ones refined just before included.
    // It gets as close to even as Jacobi iterations do in about half as many iterations,
    // and the result does not depend on the order of the cells, since no two cells of one half are neighbors
    for (int32_t iteration = 0; iteration < iterations; ++iteration)
    {
        for (int32_t parity = 0; parity < 2; ++parity)
        {
            for (int32_t z = 1; z < Layout.GetSizes().Z - 1; ++z)
            {
                RefinePressuresOfLayer(z, parity);
            }
        }
    }
}

void WindField::RefinePressuresOfLayer(int32_t z, int32_t parity)
{
    const core::CellCoord sizes = Layout.GetSizes();
    const float cellSize = static_cast<float>(Space.CellSize);
    const std::size_t strideY = Layout.GetStride(core::AxisY);
    const std::size_t strideZ = Layout.GetStride(core::AxisZ);
    const std::span<const float> sharesX = FreeShares[0];
    const std::span<const float> sharesY = FreeShares[1];
    const std::span<const float> sharesZ = FreeShares[2];
    const std::span<const float> shareSums = FreeShareSums;
    const std::span<const float> divergences = Divergences;
    const std::span<float> pressures = Pressures;
    for (int32_t y = 1; y < sizes.Y - 1; ++y)
    {
        // The first cell inside the box whose X + Y + Z is even or odd as parity
        const int32_t firstX = 1 + ((1 + y + z + parity) & 1);
        std::size_t index = Layout.ToIndex(core::CellCoord{ 0, y, z }) + static_cast<std::size_t>(firstX);
        for (int32_t x = firstX; x < sizes.X - 1; x += 2, index += 2)
        {
            // With no free face (e.g. in solid ground), the pressure has nothing to do
            if (shareSums[index] <= 0.0f)
            {
                pressures[index] = 0.0f;
                continue;
            }
            // The fixed faces add nothing. Written out for each side: this is the innermost loop of the wind, and runs the most
            float neighborPressureSum = sharesX[index - 1] * pressures[index - 1];
            neighborPressureSum += sharesX[index] * pressures[index + 1];
            neighborPressureSum += sharesY[index - strideY] * pressures[index - strideY];
            neighborPressureSum += sharesY[index] * pressures[index + strideY];
            neighborPressureSum += sharesZ[index - strideZ] * pressures[index - strideZ];
            neighborPressureSum += sharesZ[index] * pressures[index + strideZ];
            pressures[index] = RelaxPressure(neighborPressureSum, shareSums[index], divergences[index], cellSize);
        }
    }
}

void WindField::SubtractPressureGradients()
{
    const float cellSize = static_cast<float>(Space.CellSize);
    for (int32_t axis = 0; axis < AxisCount; ++axis)
    {
        const std::vector<float>& freeShares = FreeShares[static_cast<std::size_t>(axis)];
        std::vector<float>& velocities = Velocities[static_cast<std::size_t>(axis)];
        const std::size_t stride = Layout.GetStride(axis);
        for (std::size_t index = 0; index < velocities.size(); ++index)
        {
            // A free face always has a cell beyond it
            if (freeShares[index] > 0.0f)
            {
                velocities[index] -= (Pressures[index + stride] - Pressures[index]) / cellSize;
            }
        }
    }
}

WindVelocity WindField::FindVelocity(const core::WorldPos& pos) const
{
    const core::Result<core::CellCoord> cell = core::TryWorldToCell(Space, pos);
    if (cell.HasError() || !Layout.Contains(*cell))
    {
        return AmbientWind;
    }
    // The faces around a solid cell include faces of open cells next to it, so it is checked apart
    if (SolidShares[Layout.ToIndex(Layout.ToLocal(*cell))] >= 1.0f)
    {
        return WindVelocity{};
    }
    WindVelocity velocity;
    for (int32_t axis = 0; axis < AxisCount; ++axis)
    {
        const auto readFace = [&](std::size_t index) { return GetAverageVelocity(index, axis); };
        const auto readOutside = [&](const core::CellCoord& local) {
            core::CellCoord next = local;
            ++next[axis];
            return Layout.ContainsLocal(next) ? GetAverageEdgeVelocity(Layout.ToIndex(next), axis) : AmbientWind[axis];
        };
        velocity[axis] = BlendFacesAround(Layout, Space.CellSize, pos, axis, readFace, readOutside);
    }
    return velocity;
}

void WindField::GetVelocities(std::span<WindVelocity> velocities) const
{
    std::size_t index = 0;
    core::ForEachCellInBox(Layout.GetLocalCells(), [&](const core::CellCoord& local) {
        for (int32_t axis = 0; axis < AxisCount; ++axis)
        {
            const float velocityIn = local[axis] > 0 ? GetAverageVelocity(index - Layout.GetStride(axis), axis) : GetAverageEdgeVelocity(index, axis);
            velocities[index][axis] = (velocityIn + GetAverageVelocity(index, axis)) / 2.0f;
        }
        ++index;
    });
}

bool WindField::IsInside(const core::CellCoord& local) const
{
    // The box without the cells at its sides
    constexpr core::CellCoord OneCell{ 1, 1, 1 };
    const core::CellBox cells = Layout.GetLocalCells();
    return core::IsInBox(core::CellBox{ cells.Min + OneCell, cells.Max - OneCell }, local);
}

bool WindField::IsInBox(const core::WorldPos& pos) const
{
    const core::Result<core::CellCoord> cell = core::TryWorldToCell(Space, pos);
    return cell.HasValue() && Layout.Contains(*cell);
}

float WindField::BlendAtFace(const core::CellCoord& local, std::size_t index, int32_t faceAxis, int32_t axis) const
{
    const std::vector<float>& velocities = Velocities[static_cast<std::size_t>(axis)];
    const std::size_t nextIndex = index + Layout.GetStride(faceAxis);
    // Beyond the box, the ambient wind
    float before = AmbientWind[axis];
    float nextBefore = AmbientWind[axis];
    if (local[axis] > 0)
    {
        const std::size_t stride = Layout.GetStride(axis);
        before = velocities[index - stride];
        nextBefore = velocities[nextIndex - stride];
    }
    // Along X first, then Y, then Z, in the same order as BlendCorners, so the rounding is the same as at any other position
    if (axis < faceAxis)
    {
        return Mix(Mix(before, velocities[index]), Mix(nextBefore, velocities[nextIndex]));
    }
    return Mix(Mix(before, nextBefore), Mix(velocities[index], velocities[nextIndex]));
}

float WindField::SampleVelocity(const core::WorldPos& pos, int32_t axis) const
{
    // Outside the box the wind is the ambient one, even right next to it, where faces of the box are among the ones around the position
    if (!IsInBox(pos))
    {
        return AmbientWind[axis];
    }
    const std::vector<float>& velocities = Velocities[static_cast<std::size_t>(axis)];
    return BlendFacesAround(Layout, Space.CellSize, pos, axis, [&](std::size_t index) { return velocities[index]; }, [&](const core::CellCoord&) {
        return AmbientWind[axis];
    });
}

float WindField::GetAverageVelocity(std::size_t index, int32_t axis) const
{
    const std::size_t axisIndex = static_cast<std::size_t>(axis);
    return OpenShares[axisIndex][index] * Velocities[axisIndex][index];
}

float WindField::GetAverageEdgeVelocity(std::size_t index, int32_t axis) const
{
    return GetEdgeFaceOpenShare(SolidShares[index]) * AmbientWind[axis];
}
} // namespace fudo::wind
