// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

// Compiles DenseChunkedGrid.h with the core settings (see tests/CMakeLists.txt).
// The explicit instantiations compile every member function, for the value types the first uses need
// (float for water, std::uint16_t for material ids).

#include <cstdint>
#include <optional>
#include <type_traits>
#include <utility>

#include "fudo/core/DenseChunkedGrid.h"

template class fudo::core::DenseChunkedGrid<float>;
template class fudo::core::DenseChunkedGrid<std::uint16_t>;

namespace fudo::core
{
    namespace
    {
        static_assert(std::is_nothrow_move_constructible_v<DenseChunkedGrid<float>>);
        static_assert(std::is_nothrow_move_assignable_v<DenseChunkedGrid<float>>);
        static_assert(!std::is_copy_constructible_v<DenseChunkedGrid<float>>);
        static_assert(!std::is_copy_assignable_v<DenseChunkedGrid<float>>);

        // A const grid gives read-only access, a non-const grid gives writable access
        using Grid = DenseChunkedGrid<float>;
        static_assert(std::is_same_v<decltype(std::declval<Grid&>().TryGet(CellCoord{})), float*>);
        static_assert(std::is_same_v<decltype(std::declval<const Grid&>().TryGet(CellCoord{})), const float*>);
        static_assert(std::is_same_v<decltype(std::declval<Grid&>().FindChunkData(ChunkCoord{})), float*>);
        static_assert(std::is_same_v<decltype(std::declval<const Grid&>().FindChunkData(ChunkCoord{})), const float*>);
        static_assert(std::is_same_v<decltype(std::declval<Grid&>().GetChunkData(0)), float*>);
        static_assert(std::is_same_v<decltype(std::declval<const Grid&>().GetChunkData(0)), const float*>);

        // Views are read-only, and a missing chunk is std::nullopt
        static_assert(std::is_same_v<decltype(std::declval<Grid&>().GetChunkView(0)), ChunkView<float>>);
        static_assert(std::is_same_v<decltype(std::declval<Grid&>().FindChunkView(ChunkCoord{})), std::optional<ChunkView<float>>>);
    }
}
