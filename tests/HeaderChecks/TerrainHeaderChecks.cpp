// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <cstdint>
#include <limits>
#include <type_traits>

#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/Terrain.h"
#include "fudo/terrain/TerrainCell.h"

// Compiles the FudoTerrain headers with the core settings (see tests/CMakeLists.txt).
// Terrain::ForEachChangedChunk is a template that is only compiled where it is called,
// and no FudoTerrain .cpp calls it, so it is called here.

namespace fudo::terrain
{
namespace
{
// Commands are plain data
static_assert(std::is_trivially_copyable_v<EditCommand>);

// The cells are stored in a DenseChunkedGrid, and made valid at compile time where they can be
static_assert(std::is_trivially_copyable_v<TerrainCell>);
static_assert(IsValid(TerrainCell{}));
static_assert(!IsValid(TerrainCell{ core::EmptyMaterialId, FullFill }));
static_assert(!IsValid(TerrainCell{ 1, 0 }));
static_assert(MakeTerrainCell(core::EmptyMaterialId, FullFill) == TerrainCell{});
static_assert(MakeTerrainCell(1, 0) == TerrainCell{});
static_assert(MakeTerrainCell(1, 7) == TerrainCell{ 1, 7 });
static_assert(GetFillRatio(0) == 0.0 && GetFillRatio(FullFill) == 1.0);

// A share of the cell's height is rounded to a fill, and anything above 0 keeps the cell filled
static_assert(MakeFill(0.0) == 0 && MakeFill(-1.0) == 0 && MakeFill(std::numeric_limits<double>::quiet_NaN()) == 0);
static_assert(MakeFill(1.0e-6) == 1);
static_assert(MakeFill(0.5) == 128 && MakeFill(GetFillRatio(77)) == 77);
static_assert(MakeFill(1.0) == FullFill && MakeFill(2.0) == FullFill);

static_assert(std::is_nothrow_move_constructible_v<Terrain>);
static_assert(std::is_nothrow_move_assignable_v<Terrain>);
static_assert(!std::is_copy_constructible_v<Terrain>);
static_assert(!std::is_copy_assignable_v<Terrain>);

// ForEachChangedChunk accepts only a function that can be called with const TerrainChunkChange&
template <class Fn>
constexpr bool CanReadWith = requires(const Terrain& terrain, Fn fn) { terrain.ForEachChangedChunk(0, fn); };
static_assert(CanReadWith<void (*)(const TerrainChunkChange&)>);
static_assert(!CanReadWith<void (*)(int)>);
static_assert(!CanReadWith<void (*)(TerrainChunkChange&)>); // Changes are given as const

[[maybe_unused]] uint64_t ReadTerrain(const Terrain& terrain)
{
    int32_t count = 0;
    const core::ChangeReadResult result = terrain.ForEachChangedChunk(0, [&count](const TerrainChunkChange&) { ++count; });
    return result.Revision + static_cast<uint64_t>(count);
}
} // namespace
} // namespace fudo::terrain
