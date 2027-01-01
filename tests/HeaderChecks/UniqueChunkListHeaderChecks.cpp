// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/core/grid/UniqueChunkList.h"

// Compiles UniqueChunkList.h with the core settings (see tests/CMakeLists.txt), for chunks of cells and of columns.

template class fudo::core::UniqueChunkList<>;
template class fudo::core::UniqueChunkList<fudo::core::ColumnChunkCoord>;
