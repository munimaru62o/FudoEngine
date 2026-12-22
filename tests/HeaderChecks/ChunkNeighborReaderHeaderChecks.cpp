// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstdint>

#include "fudo/core/grid/ChunkNeighborReader.h"

// Compiles ChunkNeighborReader.h with the core settings (see tests/CMakeLists.txt), for grids of cells and of columns.

template class fudo::core::ChunkNeighborReader<float>;
template class fudo::core::ChunkNeighborReader<std::uint8_t, fudo::core::ColumnSpace>;
