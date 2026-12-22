// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <optional>
#include <type_traits>

#include "fudo/core/space/FaceStep.h"

// Compiles FaceStep.h with the core settings (see tests/CMakeLists.txt).
// TryStep is a template that is only compiled where it is called,
// and no core .cpp calls it, so it is called here.

namespace fudo::core
{
namespace
{
// A step keeps the type of the coordinate
static_assert(std::is_same_v<decltype(TryStep(CellCoord{}, FaceStep{})), std::optional<CellCoord>>);
static_assert(std::is_same_v<decltype(TryStep(ChunkCoord{}, FaceStep{})), std::optional<ChunkCoord>>);

static_assert(TryStep(CellCoord{ 1, 2, 3 }, FaceStep{ AxisY, -1 }) == CellCoord{ 1, 1, 3 });
} // namespace
} // namespace fudo::core
