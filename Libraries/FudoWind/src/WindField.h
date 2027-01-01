// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "fudo/core/grid/CellBoxLayout.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/wind/WindObstacle.h"
#include "fudo/wind/WindVelocity.h"

namespace fudo::wind
{
/**
 * @class WindField
 * @brief The values of the wind in every cell of its box, and the calculation of a step. Wind decides what is done to it and when.
 *
 * A cell is "inside" if it has a neighbor on every side, and "at the edge" otherwise.
 *
 * Each face is either free or fixed:
 * - The wind through a free face is calculated: the steps carry it, forces pull it, and the pressure corrects it.
 * - A closed face is fixed to no wind, and a face that holds the ambient wind (IsAmbientFace) is fixed to it.
 * So a fixed face, e.g. any face in solid ground, takes almost no time.
 *
 * The positions of the functions are counted from the first cell of the box ("local", see core::CellBoxLayout),
 * so nothing in the calculation depends on where the box is.
 */
class WindField
{
  private:
    static constexpr int32_t AxisCount = core::CellCoord::AxisCount;

    /** One array for each axis, with one value for the face toward + of each cell. */
    using AxisValues = std::array<std::vector<float>, AxisCount>;

  public:
    /**
     * @param space Must have passed Validate(). Its chunks are not used.
     * @param cells Must have from 1 to CellBoxLayout::MaxCellCount cells.
     */
    WindField(const core::GridSpace& space, const core::CellBox& cells, const WindVelocity& ambientWind);

  public:
    [[nodiscard]] const core::GridSpace& GetSpace() const { return Space; }
    [[nodiscard]] const core::CellBoxLayout& GetLayout() const { return Layout; }
    [[nodiscard]] const WindVelocity& GetAmbientWind() const { return AmbientWind; }

    void SetAmbientWind(const WindVelocity& wind) { AmbientWind = wind; }

    /** See Wind::SetObstacles. The cells must be in the box, and the obstacles valid, with one for each cell. */
    void SetObstacles(const core::CellBox& cells, std::span<const WindObstacle> obstacles);

    // --- The parts of a step, in order ---
    // Each goes through the layers of cells along Z, and reads only what the parts before it wrote,
    // so the result does not depend on the order of the layers.
    // (SolvePressures writes the pressures in place, but in two halves that read only each other, so it does not either.)

    void UpdateFreeFaces();
    void Advect(double stepSeconds);
    /**
     * Moves the free faces of some cells toward a velocity, the faces on all of their sides. Once for each force.
     *
     * @param cells Must be in the box.
     * @param share The share of the gap to the velocity that is closed, from 0 to 1.
     */
    void Pull(const core::CellBox& cells, const WindVelocity& toward, float share);
    void UpdateDivergences();
    void SolvePressures(int32_t iterations);
    void SubtractPressureGradients();

    // --- Reading (see the functions of Wind) ---

    /** By the index of the cell in the layout. */
    [[nodiscard]] const float& GetSolidShare(std::size_t index) const { return SolidShares[index]; }
    [[nodiscard]] const float& GetNextOpenShare(std::size_t index, int32_t axis) const { return OpenShares[static_cast<std::size_t>(axis)][index]; }

    [[nodiscard]] WindVelocity FindVelocity(const core::WorldPos& pos) const;
    void GetVelocities(std::span<WindVelocity> velocities) const;

  private:
    // The part of each step for one layer: the cells with the same Z

    void UpdateFreeFacesOfLayer(int32_t z);
    void UpdateFreeShareSumsOfLayer(int32_t z);
    void AdvectLayer(int32_t z, int32_t axis, double stepSeconds);
    void UpdateDivergencesOfLayer(int32_t z);

    /** Refines every second cell of a layer. @param parity 0 or 1: which half, split like a checkerboard. */
    void RefinePressuresOfLayer(int32_t z, int32_t parity);

    /** Whether a cell of the box has a neighbor on every side. False for a position outside the box. */
    [[nodiscard]] bool IsInside(const core::CellCoord& local) const;

    /** Whether a position is in a cell of the box. False for any position outside, including NaN. */
    [[nodiscard]] bool IsInBox(const core::WorldPos& pos) const;

    /**
     * The velocity along an axis at the center of a face of a cell that is not across that axis, halfway between the 4 faces around it.
     *
     * @param faceAxis The face is the one toward + along it. There must be a cell beyond the face.
     */
    [[nodiscard]] float BlendAtFace(const core::CellCoord& local, std::size_t index, int32_t faceAxis, int32_t axis) const;

    /** The velocity along an axis where the air at a position comes from, as the steps use it: through the open part of each face. */
    [[nodiscard]] float SampleVelocity(const core::WorldPos& pos, int32_t axis) const;

    /** The average velocity over the whole face toward + of a cell: the velocity through its open part, times how open it is. */
    [[nodiscard]] float GetAverageVelocity(std::size_t index, int32_t axis) const;

    /**
     * The same for the face toward - of a cell at the edge that has no cell before it. No cell holds the face,
     * so it has the ambient wind, and is as open as the cell leaves it.
     */
    [[nodiscard]] float GetAverageEdgeVelocity(std::size_t index, int32_t axis) const;

  private:
    core::GridSpace Space;
    core::CellBoxLayout Layout;
    WindVelocity AmbientWind;

    // One value for each cell in each array, by the index of the layout

    /** The velocity through the open part of each face toward + (m/s). The face toward - belongs to the cell before it. */
    AxisValues Velocities;

    /** The velocities after the advection of a step, before they replace the ones above. Only used during Advect. */
    AxisValues AdvectedVelocities;

    /** How much of the cell solid things fill, from 0 (open) to 1 (solid). Set by SetObstacles. */
    std::vector<float> SolidShares;

    /** How open the face of the cell toward + along each axis is, from 0 (closed) to 1 (open). Set by SetObstacles. */
    AxisValues OpenShares;

    /** The open share of a free face, and 0 for a fixed one. Only used during a step. */
    AxisValues FreeShares;

    /** The sum of the free shares of the six faces of a cell inside. 0 at the edge. Only used during a step. */
    std::vector<float> FreeShareSums;

    /** How much more air flows out of the cell than into it, per second (1/s). 0 at the edge, which is not kept even. Only used during a step. */
    std::vector<float> Divergences;

    /**
     * The pressure of the cell, times the seconds of a step and divided by the density of the air (m^2/s), so a step subtracts its difference
     * between two cells, divided by CellSize, from the velocity on their face.
     * 0 at the edge, and in the cells without a free face.
     * Kept between steps, so the next step starts from it and needs fewer iterations.
     */
    std::vector<float> Pressures;
};
} // namespace fudo::wind
