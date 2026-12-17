// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstdint>
#include <span>
#include <type_traits>
#include <utility>

#include "fudo/core/grid/ChunkView.h"

// Compiles ChunkView.h with the core settings (see tests/CMakeLists.txt).
// The explicit instantiations compile every member function, for the value types the first uses need
// (float for water, std::uint16_t for material ids).

template class fudo::core::ChunkView<float>;
template class fudo::core::ChunkView<std::uint16_t>;

namespace fudo::core
{
namespace
{
// Small and trivially copyable, so it is passed by value
static_assert(std::is_trivially_copyable_v<ChunkView<float>>);

// Read-only: every access gives const values
static_assert(std::is_same_v<decltype(std::declval<ChunkView<float>&>().Get(CellCoord{})), const float&>);
static_assert(std::is_same_v<decltype(std::declval<ChunkView<float>&>().GetAt(0)), const float&>);
static_assert(std::is_same_v<decltype(std::declval<ChunkView<float>&>().GetData()), std::span<const float>>);

// Copies, so a reference bound to the result does not dangle when the view is a temporary
static_assert(std::is_same_v<decltype(std::declval<ChunkView<float>&>().GetSpace()), GridSpace>);
static_assert(std::is_same_v<decltype(std::declval<ChunkView<float>&>().GetCoord()), ChunkCoord>);
} // namespace
} // namespace fudo::core
