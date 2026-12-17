// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <type_traits>
#include <utility>

// The grid before the space, the order in which the space's functions are declared after the grid's template
#include "fudo/core/grid/DenseChunkedGrid.h"

#include "fudo/core/space/ColumnSpace.h"

// Compiles ColumnSpace.h, and the grid and view of columns, with the core settings (see tests/CMakeLists.txt).

template class fudo::core::DenseChunkedGrid<float, fudo::core::ColumnSpace>;
template class fudo::core::ChunkView<float, fudo::core::ColumnSpace>;

namespace fudo::core
{
namespace
{
using ColumnGrid = DenseChunkedGrid<float, ColumnSpace>;
static_assert(std::is_same_v<decltype(std::declval<const ColumnGrid&>().GetChunkCoord(0)), ColumnChunkCoord>);
static_assert(std::is_same_v<decltype(std::declval<const ColumnGrid&>().GetChunkView(0)), ChunkView<float, ColumnSpace>>);
static_assert(std::is_trivially_copyable_v<ChunkView<float, ColumnSpace>>);

// Coordinates of cells and columns cannot be mixed up
template <class Grid, class Coord>
constexpr bool CanGetWith = requires(const Grid& grid, const Coord& coord) { grid.TryGet(coord); };
static_assert(CanGetWith<ColumnGrid, ColumnCoord>);
static_assert(!CanGetWith<ColumnGrid, CellCoord>);
static_assert(!CanGetWith<ColumnGrid, ColumnChunkCoord>);
static_assert(CanGetWith<DenseChunkedGrid<float>, CellCoord>);
static_assert(!CanGetWith<DenseChunkedGrid<float>, ColumnCoord>);
} // namespace
} // namespace fudo::core
