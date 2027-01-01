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

using fudo::core::AxisX;
using fudo::core::AxisY;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ChunkView;
using fudo::core::ColumnBox;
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

TEST_CASE("GetIndexStride is how much the index of a column grows with one step along an axis", "[core][column-space]")
{
    const ColumnSpace space{ 0.5, GENERATE(1, 3) };
    CAPTURE(space.ChunkShift);
    CHECK(GetIndexStride(space, AxisX) == LocalToIndex(space, ColumnCoord{ 1, 0 }));
    CHECK(GetIndexStride(space, AxisY) == LocalToIndex(space, ColumnCoord{ 0, 1 }));
}

TEST_CASE("ForEachColumnInChunk gives every column of a chunk in the order of its array", "[core][column-space]")
{
    const ColumnSpace space{ 0.5, GENERATE(0, 1, 3) };
    CAPTURE(space.ChunkShift);
    std::size_t expected = 0;
    ForEachColumnInChunk(space, [&](std::size_t index, const ColumnCoord& local) {
        REQUIRE(index == expected);
        REQUIRE(local == IndexToLocal(space, static_cast<int32_t>(index)));
        ++expected;
    });
    CHECK(expected == static_cast<std::size_t>(GetCellsPerChunk(space)));
}

TEST_CASE("GetColumnCount counts the columns of a rectangle, and 0 for an empty one", "[core][column-space]")
{
    STATIC_REQUIRE(GetColumnCount(ColumnBox{ ColumnCoord{ -1, 2 }, ColumnCoord{ 1, 5 } }) == 12);
    STATIC_REQUIRE(GetColumnCount(ColumnBox{ ColumnCoord{ 3, 3 }, ColumnCoord{ 3, 3 } }) == 1);
    STATIC_REQUIRE(GetColumnCount(fudo::core::EmptyColumnBox) == 0);

    // 2^32 x 2^30 = 2^62 columns, which fits in int64_t
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    constexpr int64_t Count62 = int64_t{ 1 } << 62;
    STATIC_REQUIRE(GetColumnCount(ColumnBox{ ColumnCoord{ Lowest, 0 }, ColumnCoord{ Highest, (int32_t{ 1 } << 30) - 1 } }) == Count62);
}

TEST_CASE("ForEachColumnInBox visits every column once, along X first, then Y", "[core][column-space]")
{
    std::vector<ColumnCoord> columns;
    ForEachColumnInBox(ColumnBox{ ColumnCoord{ -1, 4 }, ColumnCoord{ 0, 5 } }, [&](const ColumnCoord& column) { columns.push_back(column); });
    CHECK(columns == std::vector<ColumnCoord>{ ColumnCoord{ -1, 4 }, ColumnCoord{ 0, 4 }, ColumnCoord{ -1, 5 }, ColumnCoord{ 0, 5 } });

    int32_t count = 0;
    ForEachColumnInBox(fudo::core::EmptyColumnBox, [&](const ColumnCoord&) { ++count; });
    CHECK(count == 0);

    // A rectangle empty only on X returns at once, without running through its Y range
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    ForEachColumnInBox(ColumnBox{ ColumnCoord{ 1, Lowest }, ColumnCoord{ 0, Highest } }, [&](const ColumnCoord&) { ++count; });
    CHECK(count == 0);

    // Ends at the largest coordinate
    count = 0;
    ForEachColumnInBox(ColumnBox{ ColumnCoord{ Highest, Highest }, ColumnCoord{ Highest, Highest } }, [&](const ColumnCoord&) { ++count; });
    CHECK(count == 1);
}

TEST_CASE("ForEachColumnChunkInBox visits every chunk once, along X first, then Y", "[core][column-space]")
{
    using fudo::core::ColumnChunkBox;
    std::vector<ColumnChunkCoord> chunks;
    const auto add = [&chunks](const ColumnChunkCoord& chunk) { chunks.push_back(chunk); };
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();

    SECTION("All chunks of the rectangle")
    {
        fudo::core::ForEachColumnChunkInBox(ColumnChunkBox{ { -1, 4 }, { 0, 5 } }, add);
        CHECK(chunks == std::vector<ColumnChunkCoord>{ { -1, 4 }, { 0, 4 }, { -1, 5 }, { 0, 5 } });
    }
    SECTION("A rectangle empty only on X returns at once, without running through its Y range")
    {
        fudo::core::ForEachColumnChunkInBox(ColumnChunkBox{ { 1, Lowest }, { 0, Highest } }, add);
        CHECK(chunks.empty());
    }
    SECTION("Ends at the largest coordinate")
    {
        fudo::core::ForEachColumnChunkInBox(ColumnChunkBox{ { Highest, Highest }, { Highest, Highest } }, add);
        CHECK(chunks == std::vector<ColumnChunkCoord>{ { Highest, Highest } });
    }
}

TEST_CASE("CellToWorldCenter gives the center of a column at a height", "[core][column-space]")
{
    const fudo::core::WorldPos center = fudo::core::CellToWorldCenter(fudo::core::ColumnSpace{ 0.5, 3 }, ColumnCoord{ -1, 2 }, 7.5);
    CHECK(center == fudo::core::WorldPos{ -0.25, 1.25, 7.5 });
}

TEST_CASE("HasChunksOver tells whether every column of a rectangle is in a chunk", "[core][column-space]")
{
    DenseChunkedGrid<float, ColumnSpace> depths(WaterSpace);
    depths.CreateChunk(ColumnChunkCoord{ 0, 0 }, 0.0f);
    depths.CreateChunk(ColumnChunkCoord{ 1, 0 }, 0.0f);

    CHECK(depths.HasChunksOver(ColumnBox{ ColumnCoord{ 2, 2 }, ColumnCoord{ 15, 7 } }));
    CHECK_FALSE(depths.HasChunksOver(ColumnBox{ ColumnCoord{ 2, 2 }, ColumnCoord{ 16, 7 } }));
    CHECK_FALSE(depths.HasChunksOver(ColumnBox{ ColumnCoord{ 2, 2 }, ColumnCoord{ 15, 8 } }));
    CHECK(depths.HasChunksOver(fudo::core::EmptyColumnBox));
}

#if FUDO_ENABLE_ASSERTS
TEST_CASE("A rectangle with more columns than int64_t holds is caught by an assert", "[core][column-space]")
{
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    const fudo::tests::ScopedAssertSpy spy;
    CHECK(GetColumnCount(ColumnBox{ ColumnCoord{ Lowest, Lowest }, ColumnCoord{ Highest, Highest } }) == std::numeric_limits<int64_t>::max());
    CHECK(spy.GetFailureCount() == 1);
}

TEST_CASE("A position outside the chunk is caught by an assert", "[core][column-space]")
{
    const ColumnCoord local = GENERATE(ColumnCoord{ -1, 0 }, ColumnCoord{ 0, -1 }, ColumnCoord{ 8, 0 }, ColumnCoord{ 0, 8 });
    const fudo::tests::ScopedAssertSpy spy;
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
    const auto valueOf = [](const ColumnCoord& column) { return static_cast<float>(column.X * 100 + column.Y); };
    const ColumnBox columns{ ColumnCoord{ -8, -8 }, ColumnCoord{ 7, 7 } };
    ForEachColumnInBox(columns, [&](const ColumnCoord& column) { grid.Set(column, valueOf(column)); });
    ForEachColumnInBox(columns, [&](const ColumnCoord& column) {
        CAPTURE(column);
        CHECK(grid.Get(column) == valueOf(column));
    });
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

TEST_CASE("WorldBoxToCells gives the columns whose centers are inside the box, whatever its heights", "[core][column-space]")
{
    // 0.5 m columns: the center of column i is at i * 0.5 + 0.25
    SECTION("A box over whole columns, around the origin")
    {
        const fudo::core::Result<ColumnBox> box = WorldBoxToCells(FineSpace, WorldPos{ -0.5, 0.0, 100.0 }, WorldPos{ 0.5, 1.0, -100.0 });
        REQUIRE(box.HasValue());
        CHECK(box->Min == ColumnCoord{ -1, 0 });
        CHECK(box->Max == ColumnCoord{ 0, 1 });
    }
    SECTION("A box thinner than a column has none")
    {
        const fudo::core::Result<ColumnBox> box = WorldBoxToCells(FineSpace, WorldPos{ 0.0, 0.3, 0.0 }, WorldPos{ 1.0, 0.7, 0.0 });
        REQUIRE(box.HasValue());
        CHECK(IsEmpty(*box));
    }
    SECTION("A box outside the range of column coordinates fails")
    {
        constexpr double Far = 1.0e12;
        CHECK(WorldBoxToCells(FineSpace, WorldPos{ 0.0, 0.0, 0.0 }, WorldPos{ Far, 1.0, 0.0 }).GetError().Code == ErrorCode::OutOfRange);
        const double nan = std::numeric_limits<double>::quiet_NaN();
        CHECK(WorldBoxToCells(FineSpace, WorldPos{ nan, 0.0, 0.0 }, WorldPos{ 1.0, 1.0, 0.0 }).GetError().Code == ErrorCode::OutOfRange);
    }
}
