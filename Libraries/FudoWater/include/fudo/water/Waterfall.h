// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/FaceStep.h"

namespace fudo::water
{
/**
 * @struct Waterfall
 * @brief A side between two columns where water falls over the edge of the higher one, from Water::ForEachWaterfall.
 *
 * The fall itself is not calculated: the water is in the lower column at once. This tells where to draw it.
 * A wide waterfall is made of several, one for each column along its edge.
 */
struct Waterfall
{
    /** The column that the water falls from. */
    core::ColumnCoord Column;

    /** The step from Column to the one that the water falls into, along X or Y. */
    core::FaceStep Direction;

    /** The height of the edge: the floor that the water stands on in Column (m). */
    float EdgeHeight = 0.0f;

    /** The depth of the water over the edge (m). Up to the ceiling where it comes out of a passage that is full. */
    float Depth = 0.0f;

    /** The level of the water that it falls onto, or the height of the floor there if it is dry (m). Never above EdgeHeight. */
    float LowerLevel = 0.0f;

    /** How much water falls (m^3/s). More than 0. */
    float Flow = 0.0f;

    /**
     * How fast the water goes over the edge along Direction (m/s). 0 if Depth is less than MinWaterVelocityDepth.
     * Often faster than real water, since the whole drop drives the flow over the edge. Limit it to draw the fall.
     */
    float Speed = 0.0f;
};

/** The middle of the edge that the water falls over. It is one column wide, across Waterfall::Direction. */
[[nodiscard]] inline core::WorldPos GetEdgeCenter(const core::ColumnSpace& space, const Waterfall& waterfall)
{
    constexpr double CenterOffset = 0.5;
    const double halfStep = CenterOffset * waterfall.Direction.Delta;
    const double stepX = waterfall.Direction.Axis == core::AxisX ? halfStep : 0.0;
    const double stepY = waterfall.Direction.Axis == core::AxisY ? halfStep : 0.0;
    return core::WorldPos{
        (waterfall.Column.X + CenterOffset + stepX) * space.CellSize,
        (waterfall.Column.Y + CenterOffset + stepY) * space.CellSize,
        waterfall.EdgeHeight,
    };
}
} // namespace fudo::water
