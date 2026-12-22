// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>

#include "Fakes/AssertSpy.h"
#include "Support/CoreStringMakers.h"
#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/grid/DenseChunkedGrid.h"

using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ChunkView;
using fudo::core::DenseChunkedGrid;
using fudo::core::GridSpace;

namespace
{
/** 4^3 cells per chunk. */
constexpr GridSpace WaterSpace{ 1.0, 2 };

/** A different value for every cell of the grid, so a wrong cell is noticed. */
float CellValue(const CellCoord& cell)
{
    constexpr float StepX = 1.0f;
    constexpr float StepY = 100.0f;
    constexpr float StepZ = 10000.0f;
    return static_cast<float>(cell.X) * StepX + static_cast<float>(cell.Y) * StepY + static_cast<float>(cell.Z) * StepZ;
}

void FillChunk(DenseChunkedGrid<float>& grid, const ChunkCoord& chunk)
{
    const std::span<float> data = grid.CreateChunk(chunk, 0.0f);
    const CellCoord origin = fudo::core::ChunkToCell(WaterSpace, chunk);
    for (int32_t i = 0; i < GetCellsPerChunk(grid.GetSpace()); ++i)
    {
        data[static_cast<std::size_t>(i)] = CellValue(origin + fudo::core::IndexToLocal(WaterSpace, i));
    }
}
} // namespace

TEST_CASE("A chunk view reads the cells of its chunk", "[core][chunk-view]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    const ChunkCoord chunk{ -1, 2, 0 };
    FillChunk(grid, chunk);

    const ChunkView<float> view = grid.GetChunkView(0);
    CHECK(view.GetCoord() == chunk);
    CHECK(view.GetSpace().ChunkShift == WaterSpace.ChunkShift);
    CHECK(view.GetCellCount() == GetCellsPerChunk(grid.GetSpace()));
    CHECK(view.GetData().data() == grid.GetChunkData(0).data());
    CHECK(view.GetData().size() == grid.GetChunkData(0).size());

    // Every position inside the chunk gives the value of the matching cell of the grid
    const CellCoord origin = fudo::core::ChunkToCell(WaterSpace, chunk);
    for (int32_t i = 0; i < view.GetCellCount(); ++i)
    {
        const CellCoord local = fudo::core::IndexToLocal(WaterSpace, i);
        REQUIRE(view.Get(local) == grid.Get(origin + local));
    }
}

TEST_CASE("A chunk view reads a cell by an index of the chunk's array", "[core][chunk-view]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    FillChunk(grid, ChunkCoord{ 2, -1, 0 });
    const ChunkView<float> view = grid.GetChunkView(0);

    // The index and the position inside the chunk give the same cell
    for (int32_t i = 0; i < view.GetCellCount(); ++i)
    {
        REQUIRE(view.GetAt(i) == view.Get(fudo::core::IndexToLocal(WaterSpace, i)));
    }
}

TEST_CASE("FindChunkView finds a chunk by its coordinate", "[core][chunk-view]")
{
    DenseChunkedGrid<float> grid(WaterSpace);
    const ChunkCoord first{ 0, 0, 0 };
    const ChunkCoord second{ 3, -2, 1 };
    FillChunk(grid, first);
    FillChunk(grid, second);

    const std::optional<ChunkView<float>> view = grid.FindChunkView(second);
    REQUIRE(view.has_value());
    CHECK(view->GetCoord() == second);
    CHECK(view->GetData().data() == grid.FindChunkData(second).data());

    CHECK_FALSE(grid.FindChunkView(ChunkCoord{ 9, 9, 9 }).has_value());
}

TEST_CASE("A chunk view shows later changes to the chunk", "[core][chunk-view]")
{
    // A view points to the chunk's values. It is not a copy.
    DenseChunkedGrid<float> grid(WaterSpace);
    const ChunkCoord chunk{ 0, 0, 0 };
    grid.CreateChunk(chunk, 0.0f);
    const ChunkView<float> view = grid.GetChunkView(0);

    constexpr float Written = 5.0f;
    const CellCoord cell{ 1, 2, 3 };
    grid.Set(cell, Written);
    CHECK(view.Get(fudo::core::CellToLocal(WaterSpace, cell)) == Written);
}

TEST_CASE("A chunk view stays valid when another chunk is removed", "[core][chunk-view]")
{
    // RemoveChunk moves the last chunk into the removed chunk's place, but its array stays where it is
    DenseChunkedGrid<float> grid(WaterSpace);
    const ChunkCoord removed{ 0, 0, 0 };
    const ChunkCoord kept{ 1, 0, 0 };
    FillChunk(grid, removed);
    FillChunk(grid, kept);

    const ChunkView<float> view = grid.GetChunkView(1);
    REQUIRE(view.GetCoord() == kept);
    grid.RemoveChunk(removed);

    const CellCoord origin = fudo::core::ChunkToCell(WaterSpace, kept);
    CHECK(view.GetData().data() == grid.FindChunkData(kept).data());
    CHECK(view.Get(CellCoord{ 0, 0, 0 }) == CellValue(origin));
    CHECK(grid.GetChunkView(0).GetCoord() == kept);
}

TEST_CASE("A chunk view can be made over any array in the order of LocalToIndex", "[core][chunk-view]")
{
    // e.g. a simulation's own buffer, not a DenseChunkedGrid
    constexpr GridSpace OneCellChunks{ 1.0, 0 };
    constexpr std::uint16_t Material = 7;
    const std::uint16_t cells[] = { Material };

    const ChunkView<std::uint16_t> view(OneCellChunks, ChunkCoord{ 4, 5, 6 }, cells);
    CHECK(view.GetCellCount() == 1);
    CHECK(view.Get(CellCoord{ 0, 0, 0 }) == Material);
}

#if FUDO_ENABLE_ASSERTS

TEST_CASE("A chunk view without one value for each cell is caught by FUDO_ASSERT", "[core][chunk-view]")
{
    const fudo::tests::ScopedAssertSpy spy;
    const ChunkView<float> empty(WaterSpace, ChunkCoord{ 0, 0, 0 }, {});
    CHECK(spy.GetFailureCount() == 1);
    CHECK(empty.GetData().empty());

    const float tooFew[3] = {};
    const ChunkView<float> partial(WaterSpace, ChunkCoord{ 0, 0, 0 }, tooFew);
    CHECK(spy.GetFailureCount() == 2);
    CHECK(partial.GetData().size() == std::size(tooFew));
}

TEST_CASE("An index outside the chunk is caught by FUDO_ASSERT", "[core][chunk-view]")
{
    // The values around the view, so a read past either end stays inside this array
    float cells[3] = {};
    constexpr GridSpace OneCellChunks{ 1.0, 0 };
    const ChunkView<float> view(OneCellChunks, ChunkCoord{ 0, 0, 0 }, std::span<const float>(&cells[1], 1));

    const fudo::tests::ScopedAssertSpy spy;
    [[maybe_unused]] const float& below = view.GetAt(-1);
    CHECK(spy.GetFailureCount() == 1);
    [[maybe_unused]] const float& past = view.GetAt(view.GetCellCount());
    CHECK(spy.GetFailureCount() == 2);
}

#endif
