// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

#include "Fakes/AssertSpy.h"
#include "Support/CoreStringMakers.h"
#include "fudo/core/base/Assert.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/GridSpace.h"

using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ChunkView;
using fudo::core::ColumnChunkCoord;
using fudo::core::ColumnCoord;
using fudo::core::ColumnSpace;
using fudo::core::DenseChunkedGrid;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::WorldPos;

namespace
{
constexpr ColumnSpace WaterSpace{ 1.0, 3 };
constexpr ColumnSpace FineSpace{ 0.5, 4 };
} // namespace

TEST_CASE("A ColumnSpace follows the same rules as a GridSpace", "[core][column-space]")
{
    CHECK(Validate(WaterSpace).IsSuccess());
    CHECK(Validate(FineSpace).IsSuccess());
    CHECK(Validate(ColumnSpace{}).HasError());
    CHECK(Validate(ColumnSpace{ 0.3, 3 }).HasError());
    CHECK(Validate(ColumnSpace{ 1.0, fudo::core::MaxChunkShift + 1 }).HasError());
}

TEST_CASE("A column lines up with the cells of a GridSpace of the same size", "[core][column-space]")
{
    const ColumnSpace space = GENERATE(WaterSpace, FineSpace);
    const GridSpace gridSpace{ space.CellSize, space.ChunkShift };
    const WorldPos pos = GENERATE(WorldPos{ 0.0, 0.0, 0.0 }, WorldPos{ -0.1, 7.9, 3.0 }, WorldPos{ 8.0, -8.0, -100.0 }, WorldPos{ -8.1, 123.4, 0.5 });
    CAPTURE(space.CellSize, pos);

    const ColumnCoord column = WorldToCell(space, pos);
    const CellCoord cell = WorldToCell(gridSpace, pos);
    CHECK(column == ColumnCoord{ cell.X, cell.Y });

    const ColumnChunkCoord chunk = CellToChunk(space, column);
    const ChunkCoord gridChunk = CellToChunk(gridSpace, cell);
    CHECK(chunk == ColumnChunkCoord{ gridChunk.X, gridChunk.Y });
    CHECK(ChunkToCell(space, chunk) + CellToLocal(space, column) == column);
}

TEST_CASE("Positions at any height are in the same column", "[core][column-space]")
{
    CHECK(WorldToCell(WaterSpace, WorldPos{ 2.5, -0.5, -1000.0 }) == ColumnCoord{ 2, -1 });
    CHECK(WorldToCell(WaterSpace, WorldPos{ 2.5, -0.5, 1000.0 }) == ColumnCoord{ 2, -1 });
}

TEST_CASE("TryWorldToCell fails for a position outside the range of columns", "[core][column-space]")
{
    const auto inside = TryWorldToCell(WaterSpace, WorldPos{ -0.5, 1.5, 0.0 });
    REQUIRE(inside.HasValue());
    CHECK(inside.GetValue() == ColumnCoord{ -1, 1 });

    const double outside =
        GENERATE(std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), static_cast<double>(INT32_MAX) + 1.0);
    const bool isX = GENERATE(true, false);
    CAPTURE(outside, isX);
    const auto result = TryWorldToCell(WaterSpace, isX ? WorldPos{ outside, 0.0, 0.0 } : WorldPos{ 0.0, outside, 0.0 });
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::OutOfRange);
}

TEST_CASE("The index of a column in its chunk goes along X first", "[core][column-space]")
{
    const ColumnSpace space = GENERATE(WaterSpace, FineSpace, ColumnSpace{ 1.0, 0 });
    const int32_t size = GetChunkSizeInCells(space);
    REQUIRE(GetCellsPerChunk(space) == size * size);

    int32_t expected = 0;
    for (int32_t y = 0; y < size; ++y)
    {
        for (int32_t x = 0; x < size; ++x)
        {
            const ColumnCoord local{ x, y };
            CHECK(LocalToIndex(space, local) == expected);
            CHECK(IndexToLocal(space, expected) == local);
            ++expected;
        }
    }
}

#if FUDO_ENABLE_ASSERTS
TEST_CASE("A position outside the chunk is caught by an assert", "[core][column-space]")
{
    const ColumnCoord local = GENERATE(ColumnCoord{ -1, 0 }, ColumnCoord{ 0, -1 }, ColumnCoord{ 8, 0 }, ColumnCoord{ 0, 8 });
    const fudo::test::ScopedAssertSpy spy;
    static_cast<void>(LocalToIndex(WaterSpace, local));
    CHECK(spy.GetFailureCount() == 1);
}
#endif

TEST_CASE("A grid of columns stores one value per column across chunk boundaries", "[core][column-space]")
{
    DenseChunkedGrid<float, ColumnSpace> grid(WaterSpace);
    CHECK(GetCellsPerChunk(grid.GetSpace()) == 64);

    const std::vector<ColumnChunkCoord> chunks{
        ColumnChunkCoord{ 0, 0 },
        ColumnChunkCoord{ -1, 0 },
        ColumnChunkCoord{ 0, -1 },
        ColumnChunkCoord{ -1, -1 },
    };
    for (const ColumnChunkCoord& chunk : chunks)
    {
        grid.CreateChunk(chunk, 0.0f);
    }

    // Every column around the corner that the four chunks share gets its own value
    const auto valueOf = [](int32_t x, int32_t y) { return static_cast<float>(x * 100 + y); };
    for (int32_t y = -8; y < 8; ++y)
    {
        for (int32_t x = -8; x < 8; ++x)
        {
            grid.Set(ColumnCoord{ x, y }, valueOf(x, y));
        }
    }
    for (int32_t y = -8; y < 8; ++y)
    {
        for (int32_t x = -8; x < 8; ++x)
        {
            CAPTURE(x, y);
            CHECK(grid.Get(ColumnCoord{ x, y }) == valueOf(x, y));
        }
    }
    CHECK(grid.TryGet(ColumnCoord{ 8, 0 }) == nullptr);

    // The chunks are visited in the order they were created, like in a grid of cells
    REQUIRE(grid.GetChunkCount() == static_cast<int32_t>(chunks.size()));
    for (std::size_t i = 0; i < chunks.size(); ++i)
    {
        CHECK(grid.GetChunkCoord(static_cast<int32_t>(i)) == chunks[i]);
    }
}

TEST_CASE("A view of a chunk of columns reads the grid's values", "[core][column-space]")
{
    DenseChunkedGrid<float, ColumnSpace> grid(WaterSpace);
    grid.CreateChunk(ColumnChunkCoord{ -1, 2 }, 0.0f);
    const ColumnCoord column{ -3, 17 };
    grid.Set(column, 2.5f);

    const std::optional<ChunkView<float, ColumnSpace>> view = grid.FindChunkView(CellToChunk(WaterSpace, column));
    REQUIRE(view.has_value());
    CHECK(view->GetCoord() == ColumnChunkCoord{ -1, 2 });
    CHECK(view->GetCellCount() == GetCellsPerChunk(grid.GetSpace()));
    const ColumnCoord local = CellToLocal(WaterSpace, column);
    CHECK(view->Get(local) == 2.5f);
    CHECK(view->GetAt(LocalToIndex(WaterSpace, local)) == 2.5f);
    CHECK_FALSE(grid.FindChunkView(ColumnChunkCoord{ 0, 2 }).has_value());
}

TEST_CASE("IsChunkInCellRange accepts exactly the chunks whose columns fit in int32_t", "[core][column-space]")
{
    constexpr int32_t Shift = 4;
    const fudo::core::ColumnSpace space{ 1.0, Shift };
    const int32_t first = std::numeric_limits<int32_t>::min() >> Shift;
    const int32_t last = std::numeric_limits<int32_t>::max() >> Shift;
    CHECK(IsChunkInCellRange(space, fudo::core::ColumnChunkCoord{ first, last }));
    CHECK_FALSE(IsChunkInCellRange(space, fudo::core::ColumnChunkCoord{ first - 1, 0 }));
    CHECK_FALSE(IsChunkInCellRange(space, fudo::core::ColumnChunkCoord{ 0, last + 1 }));
}

TEST_CASE("GetCellArea is the area of a column in square meters", "[core][column-space]")
{
    CHECK(GetCellArea(fudo::core::ColumnSpace{ 0.5, 0 }) == 0.25);
    CHECK(GetCellArea(fudo::core::ColumnSpace{ 4.0, 3 }) == 16.0);
}

TEST_CASE("WorldBoxToChunks gives the chunks that cover a box", "[core][column-space]")
{
    using fudo::core::ColumnChunkBox;
    using fudo::core::ColumnChunkCoord;
    using fudo::core::WorldPos;
    const fudo::core::ColumnSpace space{ 0.5, 4 }; // Chunks of 8 m

    SECTION("A box on the boundaries of chunks does not add chunks outside")
    {
        const fudo::core::Result<ColumnChunkBox> chunks = WorldBoxToChunks(space, WorldPos{ -16.0, 0.0, 5.0 }, WorldPos{ 8.0, 16.0, -5.0 });
        REQUIRE(chunks.HasValue());
        CHECK(chunks->Min == ColumnChunkCoord{ -2, 0 });
        CHECK(chunks->Max == ColumnChunkCoord{ 0, 1 });
    }
    SECTION("A chunk that the box only touches a little is included")
    {
        const fudo::core::Result<ColumnChunkBox> chunks = WorldBoxToChunks(space, WorldPos{ -0.01, 7.99, 0.0 }, WorldPos{ 8.01, 8.0, 0.0 });
        REQUIRE(chunks.HasValue());
        CHECK(chunks->Min == ColumnChunkCoord{ -1, 0 });
        CHECK(chunks->Max == ColumnChunkCoord{ 1, 0 });
    }
    SECTION("A box without width is in one chunk")
    {
        const fudo::core::Result<ColumnChunkBox> chunks = WorldBoxToChunks(space, WorldPos{ 8.0, -8.0, 0.0 }, WorldPos{ 8.0, -8.0, 0.0 });
        REQUIRE(chunks.HasValue());
        CHECK(chunks->Min == ColumnChunkCoord{ 1, -1 });
        CHECK(chunks->Max == ColumnChunkCoord{ 1, -1 });
    }
    SECTION("min above max")
    {
        const fudo::core::Result<ColumnChunkBox> chunks = WorldBoxToChunks(space, WorldPos{ 0.0, 1.0, 0.0 }, WorldPos{ 1.0, 0.0, 0.0 });
        REQUIRE(chunks.HasError());
        CHECK(chunks.GetError().Code == fudo::core::ErrorCode::InvalidArgument);
    }
    SECTION("Outside the range of columns")
    {
        const double bad = GENERATE(1.0e300, 2.0e9, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN());
        const fudo::core::Result<ColumnChunkBox> chunks = WorldBoxToChunks(space, WorldPos{ 0.0, 0.0, 0.0 }, WorldPos{ 1.0, bad, 0.0 });
        REQUIRE(chunks.HasError());
        CHECK(chunks.GetError().Code == fudo::core::ErrorCode::OutOfRange);
    }
}
