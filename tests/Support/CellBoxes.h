// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"

namespace fudo::tests
{
[[nodiscard]] constexpr bool IsInBox(const core::CellBox& box, const core::CellCoord& cell)
{
    return cell.X >= box.Min.X && cell.X <= box.Max.X && cell.Y >= box.Min.Y && cell.Y <= box.Max.Y && cell.Z >= box.Min.Z && cell.Z <= box.Max.Z;
}
} // namespace fudo::tests
