// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/GridSpace.h"

class UWorld;

/** Reads the collision of a level as cells, for UFudoWorldSubsystem. */
namespace FudoCollisionCapture
{
/**
 * Calls fn with columns of cells that together are the cells covered by the collision of a level,
 * each with the height of the top of the collision in its highest cell (m. See fudo::core::ForEachCellColumnInShape).
 * What is captured is described in AFudoCaptureArea. What cannot be captured is logged.
 * The same cell can be in several columns, e.g. where two meshes overlap.
 *
 * @param space Must have passed fudo::core::Validate().
 * @param area  The cells outside it are left out. Must not be empty.
 * @return The number of components that were captured.
 */
int32 ForEachCellColumn(const UWorld& level, const fudo::core::GridSpace& space, const fudo::core::CellBox& area,
    TFunctionRef<void(const fudo::core::CellBox& column, double top)> fn);
} // namespace FudoCollisionCapture
