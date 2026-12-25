// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/core/space/Coord.h"

// Compiles Coord.h with the core settings (see tests/CMakeLists.txt).
// The hidden friend operators of Vec3 and Vec2 are only compiled where they are used, so they are used here.

namespace fudo::core
{
namespace
{
static_assert(CellCoord{ 1, 2, 3 } + CellCoord{ 1, -1, 0 } == CellCoord{ 2, 1, 3 });
static_assert(ChunkCoord{ 1, 2, 3 } - ChunkCoord{ 1, -1, 0 } == ChunkCoord{ 0, 3, 3 });
static_assert(WorldPos{ 0.5, 1.0, -2.0 } + WorldPos{ 0.5, 0.0, 2.0 } == WorldPos{ 1.0, 1.0, 0.0 });
static_assert(CellCoord{} == CellCoord{ 0, 0, 0 });
static_assert(ColumnCoord{ 1, 2 } + ColumnCoord{ -1, 1 } == ColumnCoord{ 0, 3 });
static_assert(ColumnChunkCoord{ 1, 2 } - ColumnChunkCoord{ -1, 1 } == ColumnChunkCoord{ 2, 1 });
static_assert(ColumnCoord{} == ColumnCoord{ 0, 0 });
static_assert(TryMakeCoord<ColumnCoord>(1, 2) == ColumnCoord{ 1, 2 } && !TryMakeCoord<ColumnCoord>(int64_t{ INT32_MAX } + 1, 0).has_value());

// operator[] reads and writes the components in constant expressions too
static_assert(CellCoord{ 4, 5, 6 }[0] == 4 && CellCoord{ 4, 5, 6 }[1] == 5 && CellCoord{ 4, 5, 6 }[2] == 6);
static_assert(ColumnCoord{ 7, 8 }[0] == 7 && ColumnCoord{ 7, 8 }[1] == 8);
static_assert(CellCoord::AxisCount == 3 && ColumnCoord::AxisCount == 2);
static_assert(CellCoord::GetOtherAxes(1)[0] == 0 && CellCoord::GetOtherAxes(1)[1] == 2);
static_assert([] {
    WorldPos pos{};
    pos[2] = 1.5;
    return pos == WorldPos{ 0.0, 0.0, 1.5 };
}());
static_assert([] {
    ColumnChunkCoord chunk{};
    chunk[1] = -3;
    return chunk == ColumnChunkCoord{ 0, -3 };
}());
} // namespace
} // namespace fudo::core
