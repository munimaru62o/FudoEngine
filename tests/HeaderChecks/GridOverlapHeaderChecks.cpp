// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <type_traits>

#include "fudo/core/space/GridOverlap.h"

// Compiles GridOverlap.h with the core settings (see tests/CMakeLists.txt).

namespace fudo::core
{
namespace
{
static_assert(std::is_trivially_copyable_v<ColumnBox>);
static_assert(std::is_trivially_copyable_v<ColumnChunkBox>);
} // namespace
} // namespace fudo::core
