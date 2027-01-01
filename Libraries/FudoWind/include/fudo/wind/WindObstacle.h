// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>

namespace fudo::wind
{
/**
 * Faces less open than this are closed (see Wind::SetObstacles).
 * The pressure of a cell is divided by how open its faces are, so a face open by almost nothing would make it overflow.
 * With this, the pressure stays within about 1000 times what it is with open faces (see MinWindCellSize), far below the largest float.
 */
inline constexpr float MinWindOpenShare = 0.001f;

/**
 * @struct WindObstacle
 * @brief How much solid things (e.g. the terrain) are in the way of the wind in one cell, for Wind::SetObstacles.
 *
 * The faces are set apart from the cell, since a thin solid thing (e.g. a wall thinner than a cell) closes a face
 * while it fills little of the cell, and a cell partly filled from below leaves its top face open.
 * They are not checked against each other: a solid cell should have its faces closed (and its neighbors' faces toward it).
 */
struct WindObstacle
{
    /** How much of the cell solid things fill, from 0 (open) to 1 (solid). A solid cell has no wind (Wind::FindVelocity). */
    float SolidShare = 0.0f;

    /**
     * How open the faces of the cell toward +X, +Y and +Z are, from 0 (closed) to 1 (open), by the index of the axis.
     * Less than MinWindOpenShare is closed.
     * The air flows through only that much of a face. The faces toward -X, -Y and -Z are those of the cells before it.
     */
    std::array<float, 3> NextOpenShares{ 1.0f, 1.0f, 1.0f };
};
} // namespace fudo::wind
