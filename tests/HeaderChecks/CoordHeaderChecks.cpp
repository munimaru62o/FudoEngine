// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

// Compiles Coord.h with the core settings (see tests/CMakeLists.txt).
// Vec3's hidden friend operators are only compiled where they are used, so they are used here.

#include "fudo/core/Coord.h"

namespace fudo::core
{
    namespace
    {
        static_assert(CellCoord{ 1, 2, 3 } + CellCoord{ 1, -1, 0 } == CellCoord{ 2, 1, 3 });
        static_assert(ChunkCoord{ 1, 2, 3 } - ChunkCoord{ 1, -1, 0 } == ChunkCoord{ 0, 3, 3 });
        static_assert(WorldPos{ 0.5, 1.0, -2.0 } + WorldPos{ 0.5, 0.0, 2.0 } == WorldPos{ 1.0, 1.0, 0.0 });
        static_assert(CellCoord{} == CellCoord{ 0, 0, 0 });
    }
}
