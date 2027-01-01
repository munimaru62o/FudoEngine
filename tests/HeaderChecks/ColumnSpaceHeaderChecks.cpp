// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstddef>
#include <cstdint>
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

// A grid asks about the box type of its own space
static_assert(std::is_same_v<ColumnGrid::CellBoxType, ColumnBox>);
static_assert(std::is_same_v<DenseChunkedGrid<float>::CellBoxType, CellBox>);

static_assert(GetColumnCount(ColumnBox{ ColumnCoord{ 0, 0 }, ColumnCoord{ 1, 2 } }) == 6);

[[maybe_unused]] int64_t CountColumns(const ColumnBox& box)
{
    int64_t count = 0;
    ForEachColumnInBox(box, [&](const ColumnCoord&) { ++count; });
    return count;
}

[[maybe_unused]] int64_t CountColumnChunks(const ColumnChunkBox& box)
{
    int64_t count = 0;
    ForEachColumnChunkInBox(box, [&](const ColumnChunkCoord&) { ++count; });
    return count;
}

[[maybe_unused]] std::size_t CountColumnsInChunk(const ColumnSpace& space)
{
    std::size_t count = 0;
    ForEachColumnInChunk(space, [&](std::size_t, const ColumnCoord&) { ++count; });
    return count;
}
} // namespace
} // namespace fudo::core
