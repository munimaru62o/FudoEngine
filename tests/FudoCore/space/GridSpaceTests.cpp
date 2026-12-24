// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "Support/CoreStringMakers.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/GridSpace.h"

using fudo::core::AxisX;
using fudo::core::AxisY;
using fudo::core::AxisZ;
using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::WorldPos;

namespace
{
// The provisional values for the first vertical slice

/** 0.5 m cells, 16^3 cells per chunk (8 m). */
constexpr GridSpace TerrainSpace{ 0.5, 4 };

/** 1 m cells, 8^3 cells per chunk (8 m). */
constexpr GridSpace WaterSpace{ 1.0, 3 };

/** Fine cells, as a digging game might use: 1/16 m cells, 32^3 cells per chunk (2 m). */
constexpr GridSpace FineSpace{ 1.0 / 16.0, 5 };

/** WorldBoxToCells for a box that is in the range of cell coordinates. */
CellBox ToCells(const GridSpace& space, const WorldPos& min, const WorldPos& max)
{
    const fudo::core::Result<CellBox> box = WorldBoxToCells(space, min, max);
    REQUIRE(box.HasValue());
    return *box;
}

void CheckRejected(const GridSpace& space)
{
    CAPTURE(space.CellSize, space.ChunkShift);
    const fudo::core::ValidationResult result = Validate(space);
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
}
} // namespace

TEST_CASE("Two spaces are equal only if all of their values are", "[core][grid-space]")
{
    CHECK(TerrainSpace == GridSpace{ TerrainSpace.CellSize, TerrainSpace.ChunkShift });
    CHECK_FALSE(TerrainSpace == GridSpace{ TerrainSpace.CellSize * 2.0, TerrainSpace.ChunkShift });
    CHECK_FALSE(TerrainSpace == GridSpace{ TerrainSpace.CellSize, TerrainSpace.ChunkShift + 1 });
    CHECK_FALSE(TerrainSpace == GridSpace{});
}

TEST_CASE("Validate accepts powers of two as CellSize without a fixed range", "[core][grid-space]")
{
    CHECK(Validate(TerrainSpace).IsSuccess());
    CHECK(Validate(WaterSpace).IsSuccess());
    CHECK(Validate(FineSpace).IsSuccess());

    // No fixed range: which sizes make sense is up to the host
    CHECK(Validate(GridSpace{ 1.0 / 1024.0, 4 }).IsSuccess());
    CHECK(Validate(GridSpace{ std::ldexp(1.0, -30), 4 }).IsSuccess());
    CHECK(Validate(GridSpace{ 1024.0, 4 }).IsSuccess());
    CHECK(Validate(GridSpace{ std::ldexp(1.0, 30), 4 }).IsSuccess());
}

TEST_CASE("Validate limits CellSize so world positions stay finite", "[core][grid-space]")
{
    // |INT32_MIN| = 2^31 is the largest cell coordinate magnitude, so 2^31 * CellSize must be finite
    const GridSpace largest{ std::ldexp(1.0, 992), 1 };
    REQUIRE(Validate(largest).IsSuccess());

    const CellCoord extremes{ INT32_MIN, INT32_MAX, 0 };
    const WorldPos corner = CellToWorld(largest, extremes);
    CHECK(std::isfinite(corner.X));
    CHECK(std::isfinite(corner.Y));
    CHECK(std::isfinite(GetChunkSizeInMeters(largest)));

    // 2^993 would pass a check with INT32_MAX (2^31 - 1), but cell INT32_MIN would give -infinity
    CheckRejected(GridSpace{ std::ldexp(1.0, 993), 1 });
    CheckRejected(GridSpace{ std::ldexp(1.0, 1023), 1 });
}

TEST_CASE("Validate accepts ChunkShift from 0 to 10", "[core][grid-space]")
{
    CHECK(Validate(GridSpace{ 1.0, fudo::core::MinChunkShift }).IsSuccess());
    CHECK(Validate(GridSpace{ 1.0, fudo::core::MaxChunkShift }).IsSuccess());
    CHECK(fudo::core::MinChunkShift == 0);
    CHECK(fudo::core::MaxChunkShift == 10);
}

TEST_CASE("Validate rejects a CellSize that is not a positive power of two", "[core][grid-space]")
{
    CheckRejected(GridSpace{ 0.0, 3 });
    CheckRejected(GridSpace{ -1.0, 3 });
    CheckRejected(GridSpace{ 0.3, 3 });
    CheckRejected(GridSpace{ 3.0, 3 });
    CheckRejected(GridSpace{ 0.1, 3 });
    CheckRejected(GridSpace{ std::numeric_limits<double>::quiet_NaN(), 3 });
    CheckRejected(GridSpace{ std::numeric_limits<double>::infinity(), 3 });
}

TEST_CASE("Validate rejects a ChunkShift outside 0 to 10", "[core][grid-space]")
{
    CheckRejected(GridSpace{ 1.0, fudo::core::MinChunkShift - 1 });
    CheckRejected(GridSpace{ 1.0, fudo::core::MaxChunkShift + 1 });
    CheckRejected(GridSpace{ 1.0, 31 });
}

TEST_CASE("A default-constructed GridSpace is invalid", "[core][grid-space]")
{
    CheckRejected(GridSpace{});
}

TEST_CASE("Chunk sizes", "[core][grid-space]")
{
    CHECK(GetChunkSizeInCells(TerrainSpace) == 16);
    CHECK(GetChunkSizeInMeters(TerrainSpace) == 8.0);
    CHECK(GetChunkSizeInCells(WaterSpace) == 8);
    CHECK(GetChunkSizeInMeters(WaterSpace) == 8.0);
    CHECK(GetChunkSizeInCells(FineSpace) == 32);
    CHECK(GetChunkSizeInMeters(FineSpace) == 2.0);
}

TEST_CASE("A chunk of one cell (ChunkShift 0) still converts correctly", "[core][grid-space]")
{
    const GridSpace space{ 1.0, 0 };
    REQUIRE(Validate(space).IsSuccess());

    const CellCoord cell{ -3, 0, 5 };
    CHECK(CellToChunk(space, cell) == ChunkCoord{ -3, 0, 5 });
    CHECK(CellToLocal(space, cell) == CellCoord{ 0, 0, 0 });
    CHECK(ChunkToCell(space, ChunkCoord{ -3, 0, 5 }) == cell);
}

TEST_CASE("WorldToCell rounds toward negative infinity", "[core][grid-space]")
{
    const GridSpace space = GENERATE(TerrainSpace, WaterSpace, FineSpace);
    CAPTURE(space.CellSize, space.ChunkShift);
    const double size = space.CellSize;

    // Around the origin
    CHECK(WorldToCell(space, WorldPos{ 0.0, 0.0, 0.0 }) == CellCoord{ 0, 0, 0 });
    CHECK(WorldToCell(space, WorldPos{ size * 0.5, 0.0, 0.0 }) == CellCoord{ 0, 0, 0 });
    CHECK(WorldToCell(space, WorldPos{ -0.001, 0.0, 0.0 }) == CellCoord{ -1, 0, 0 });

    // A cell contains its min corner, and its max corner belongs to the next cell
    CHECK(WorldToCell(space, WorldPos{ size, 0.0, 0.0 }) == CellCoord{ 1, 0, 0 });
    CHECK(WorldToCell(space, WorldPos{ -size, 0.0, 0.0 }) == CellCoord{ -1, 0, 0 });
    CHECK(WorldToCell(space, WorldPos{ -size - 0.001, 0.0, 0.0 }) == CellCoord{ -2, 0, 0 });

    // Each axis independently
    CHECK(WorldToCell(space, WorldPos{ size * 2.5, -size * 0.5, -size * 3.0 }) == CellCoord{ 2, -1, -3 });

    // Far from the origin, double keeps the boundaries exact
    CHECK(WorldToCell(space, WorldPos{ 100000.0, -100000.0, 0.0 })
        == CellCoord{ static_cast<int32_t>(100000.0 / size), static_cast<int32_t>(-100000.0 / size), 0 });
}

TEST_CASE("WorldToCell keeps tiny negative positions below zero", "[core][grid-space]")
{
    // With CellSize > 1, dividing the smallest subnormal underflows (-denorm_min / 2 rounds to -0.0).
    // A strictly negative position must still be in cell -1, and a real zero in cell 0.
    const double cellSize = GENERATE(0.5, 1.0, 2.0, 1024.0);
    const GridSpace space{ cellSize, 0 };
    CAPTURE(cellSize);
    REQUIRE(Validate(space).IsSuccess());

    const double tiny = std::numeric_limits<double>::denorm_min();
    const double smallestNormal = std::numeric_limits<double>::min();

    CHECK(WorldToCell(space, WorldPos{ -tiny, -smallestNormal, 0.0 }) == CellCoord{ -1, -1, 0 });
    CHECK(WorldToCell(space, WorldPos{ tiny, smallestNormal, 0.0 }) == CellCoord{ 0, 0, 0 });
    CHECK(WorldToCell(space, WorldPos{ 0.0, -0.0, 0.0 }) == CellCoord{ 0, 0, 0 });
}

TEST_CASE("CellToWorldCenter gives the position half a cell from the min corner", "[core][grid-space]")
{
    const GridSpace space{ 0.5, 4 };
    CHECK(CellToWorldCenter(space, CellCoord{ 0, 0, 0 }) == WorldPos{ 0.25, 0.25, 0.25 });
    CHECK(CellToWorldCenter(space, CellCoord{ -1, 2, -3 }) == WorldPos{ -0.25, 1.25, -1.25 });
}

TEST_CASE("CellToWorld gives the min corner, and WorldToCell maps it back", "[core][grid-space]")
{
    const GridSpace space = GENERATE(TerrainSpace, WaterSpace, FineSpace);
    CAPTURE(space.CellSize, space.ChunkShift);

    CHECK(CellToWorld(space, CellCoord{ 0, 0, 0 }) == WorldPos{ 0.0, 0.0, 0.0 });
    CHECK(CellToWorld(space, CellCoord{ -1, 2, -3 }) == WorldPos{ -space.CellSize, 2.0 * space.CellSize, -3.0 * space.CellSize });

    for (int32_t i = -40; i <= 40; ++i)
    {
        const CellCoord cell{ i, -i, i * 3 };
        CAPTURE(cell);
        CHECK(WorldToCell(space, CellToWorld(space, cell)) == cell);
    }
}

TEST_CASE("CellToChunk rounds toward negative infinity", "[core][grid-space]")
{
    const GridSpace space = GENERATE(TerrainSpace, WaterSpace, FineSpace);
    CAPTURE(space.CellSize, space.ChunkShift);
    const int32_t n = GetChunkSizeInCells(space);

    CHECK(CellToChunk(space, CellCoord{ 0, 0, 0 }) == ChunkCoord{ 0, 0, 0 });
    CHECK(CellToChunk(space, CellCoord{ n - 1, 0, 0 }) == ChunkCoord{ 0, 0, 0 });
    CHECK(CellToChunk(space, CellCoord{ n, 0, 0 }) == ChunkCoord{ 1, 0, 0 });

    // Negative cells: -1 .. -n are in chunk -1, -n-1 is in chunk -2
    CHECK(CellToChunk(space, CellCoord{ -1, 0, 0 }) == ChunkCoord{ -1, 0, 0 });
    CHECK(CellToChunk(space, CellCoord{ -n, 0, 0 }) == ChunkCoord{ -1, 0, 0 });
    CHECK(CellToChunk(space, CellCoord{ -n - 1, 0, 0 }) == ChunkCoord{ -2, 0, 0 });

    // Each axis independently
    CHECK(CellToChunk(space, CellCoord{ n, -1, -n - 1 }) == ChunkCoord{ 1, -1, -2 });
}

TEST_CASE("CellToLocal stays inside the chunk, also for negative cells", "[core][grid-space]")
{
    const GridSpace space = GENERATE(TerrainSpace, WaterSpace, FineSpace);
    CAPTURE(space.CellSize, space.ChunkShift);
    const int32_t n = GetChunkSizeInCells(space);

    CHECK(CellToLocal(space, CellCoord{ 0, 0, 0 }) == CellCoord{ 0, 0, 0 });
    CHECK(CellToLocal(space, CellCoord{ n - 1, n, n + 1 }) == CellCoord{ n - 1, 0, 1 });
    CHECK(CellToLocal(space, CellCoord{ -1, -n, -n - 1 }) == CellCoord{ n - 1, 0, n - 1 });
}

TEST_CASE("Chunk origin plus local position gives the cell back", "[core][grid-space]")
{
    const GridSpace space = GENERATE(TerrainSpace, WaterSpace, FineSpace);
    CAPTURE(space.CellSize, space.ChunkShift);
    const int32_t n = GetChunkSizeInCells(space);

    for (int32_t i = -3 * n; i <= 3 * n; ++i)
    {
        const CellCoord cell{ i, -i, i / 2 };
        CAPTURE(cell);

        const CellCoord local = CellToLocal(space, cell);
        CHECK(local.X >= 0);
        CHECK(local.X < n);
        CHECK(ChunkToCell(space, CellToChunk(space, cell)) + local == cell);
    }
}

TEST_CASE("LocalToIndex and IndexToLocal are inverses, with X changing fastest", "[core][grid-space]")
{
    const int32_t shift = GENERATE(0, 1, 3, 4);
    const GridSpace space{ 1.0, shift };
    CAPTURE(shift);

    const int32_t size = fudo::core::GetChunkSizeInCells(space);
    CHECK(fudo::core::GetCellsPerChunk(space) == size * size * size);

    int32_t expected = 0;
    for (int32_t z = 0; z < size; ++z)
    {
        for (int32_t y = 0; y < size; ++y)
        {
            for (int32_t x = 0; x < size; ++x)
            {
                const CellCoord local{ x, y, z };
                REQUIRE(fudo::core::LocalToIndex(space, local) == expected);
                REQUIRE(fudo::core::IndexToLocal(space, expected) == local);
                ++expected;
            }
        }
    }
}

TEST_CASE("GetIndexStride is how much the index grows with one step along an axis", "[core][grid-space]")
{
    const GridSpace space{ 0.5, GENERATE(1, 3) };
    CAPTURE(space.ChunkShift);
    CHECK(GetIndexStride(space, AxisX) == LocalToIndex(space, CellCoord{ 1, 0, 0 }));
    CHECK(GetIndexStride(space, AxisY) == LocalToIndex(space, CellCoord{ 0, 1, 0 }));
    CHECK(GetIndexStride(space, AxisZ) == LocalToIndex(space, CellCoord{ 0, 0, 1 }));
}

TEST_CASE("ForEachCellInChunk gives every cell of a chunk in the order of its array", "[core][grid-space]")
{
    const GridSpace space{ 0.5, GENERATE(0, 1, 3) };
    CAPTURE(space.ChunkShift);
    std::size_t expected = 0;
    ForEachCellInChunk(space, [&](std::size_t index, const CellCoord& local) {
        REQUIRE(index == expected);
        REQUIRE(local == IndexToLocal(space, static_cast<int32_t>(index)));
        ++expected;
    });
    CHECK(expected == static_cast<std::size_t>(GetCellsPerChunk(space)));
}

TEST_CASE("GetCellsPerChunk fits the largest ChunkShift", "[core][grid-space]")
{
    const GridSpace space{ 1.0, fudo::core::MaxChunkShift };
    CHECK(fudo::core::GetCellsPerChunk(space) == (int32_t{ 1 } << 30));
    CHECK(fudo::core::LocalToIndex(space, CellCoord{ 1023, 1023, 1023 }) == (int32_t{ 1 } << 30) - 1);
}

TEST_CASE("Terrain and water chunks share boundaries", "[core][grid-space]")
{
    // Both have 8 m chunks, so any world position is in the chunk with the same coordinates in both grids
    for (double x = -20.0; x <= 20.0; x += 0.25)
    {
        const WorldPos pos{ x, -x, x * 0.5 };
        CAPTURE(pos);
        CHECK(WorldToChunk(TerrainSpace, pos) == WorldToChunk(WaterSpace, pos));
    }
}

TEST_CASE("WorldBoxToCells gives the cells whose centers are inside the box", "[core][grid-space]")
{
    // 0.5 m cells: the center of cell i is at i * 0.5 + 0.25
    SECTION("A box over whole cells")
    {
        // Centers 0.25 and 0.75 are inside, 1.25 is not
        const CellBox box = ToCells(TerrainSpace, WorldPos{ 0.0, 0.0, 0.0 }, WorldPos{ 1.0, 1.0, 1.0 });
        CHECK(box.Min == CellCoord{ 0, 0, 0 });
        CHECK(box.Max == CellCoord{ 1, 1, 1 });
    }
    SECTION("Centers on the box's faces are inside")
    {
        const CellBox box = ToCells(TerrainSpace, WorldPos{ 0.25, 0.25, 0.25 }, WorldPos{ 0.75, 0.75, 0.75 });
        CHECK(box.Min == CellCoord{ 0, 0, 0 });
        CHECK(box.Max == CellCoord{ 1, 1, 1 });
    }
    SECTION("Centers just outside the box's faces are not")
    {
        CHECK(IsEmpty(ToCells(TerrainSpace, WorldPos{ 0.26, 0.26, 0.26 }, WorldPos{ 0.74, 0.74, 0.74 })));
    }
    SECTION("Negative positions")
    {
        // Centers -0.75 (cell -2) and -0.25 (cell -1)
        const CellBox box = ToCells(TerrainSpace, WorldPos{ -1.0, -1.0, -1.0 }, WorldPos{ -0.01, -0.01, -0.01 });
        CHECK(box.Min == CellCoord{ -2, -2, -2 });
        CHECK(box.Max == CellCoord{ -1, -1, -1 });
    }
    SECTION("A box around the origin")
    {
        const CellBox box = ToCells(TerrainSpace, WorldPos{ -0.5, -0.5, -0.5 }, WorldPos{ 0.5, 0.5, 0.5 });
        CHECK(box.Min == CellCoord{ -1, -1, -1 });
        CHECK(box.Max == CellCoord{ 0, 0, 0 });
    }
    SECTION("A box thinner than a cell on one axis has no cells")
    {
        CHECK(IsEmpty(ToCells(TerrainSpace, WorldPos{ 0.0, 0.0, 0.3 }, WorldPos{ 1.0, 1.0, 0.7 })));
    }
    SECTION("A box with min above max has no cells")
    {
        CHECK(IsEmpty(ToCells(TerrainSpace, WorldPos{ 1.0, 0.0, 0.0 }, WorldPos{ 0.0, 1.0, 1.0 })));
    }
    SECTION("A point on a cell's center is that one cell")
    {
        const WorldPos center{ 0.75, -0.25, 1.25 };
        const CellBox box = ToCells(TerrainSpace, center, center);
        CHECK(box.Min == CellCoord{ 1, -1, 2 });
        CHECK(box.Max == CellCoord{ 1, -1, 2 });
    }
}

TEST_CASE("WorldBoxToCells decides exactly for ends right next to a center", "[core][grid-space]")
{
    // The doubles just below and just above cell 0's center (0.25)
    const double belowCenter = std::nextafter(0.25, 0.0);
    const double aboveCenter = std::nextafter(0.25, 1.0);

    // A box that ends just below the center leaves the cell out, and one that starts just above it too
    CHECK(IsEmpty(ToCells(TerrainSpace, WorldPos{ 0.0, 0.0, 0.0 }, WorldPos{ belowCenter, 1.0, 1.0 })));
    CHECK(ToCells(TerrainSpace, WorldPos{ aboveCenter, 0.0, 0.0 }, WorldPos{ 1.0, 1.0, 1.0 }).Min.X == 1);

    // A tiny positive start still includes cell 0 (its center is above it)
    const double tiny = std::numeric_limits<double>::denorm_min();
    CHECK(ToCells(TerrainSpace, WorldPos{ tiny, tiny, tiny }, WorldPos{ 1.0, 1.0, 1.0 }).Min == CellCoord{ 0, 0, 0 });
}

TEST_CASE("WorldBoxToCells handles the ends of the range of cell coordinates", "[core][grid-space]")
{
    const double cellSize = TerrainSpace.CellSize;
    const double highest = static_cast<double>(std::numeric_limits<int32_t>::max());
    const double lowest = static_cast<double>(std::numeric_limits<int32_t>::min());

    SECTION("The highest and lowest cells")
    {
        const WorldPos highCenter{ (highest + 0.5) * cellSize, 0.25, 0.25 };
        CHECK(ToCells(TerrainSpace, highCenter, highCenter).Min.X == std::numeric_limits<int32_t>::max());
        const WorldPos lowCenter{ (lowest + 0.5) * cellSize, 0.25, 0.25 };
        CHECK(ToCells(TerrainSpace, lowCenter, lowCenter).Min.X == std::numeric_limits<int32_t>::min());
    }
    SECTION("A box past the center of the highest cell is empty, not out of range")
    {
        // Its first cell would be one past int32_t
        const WorldPos pastCenter{ (highest + 0.75) * cellSize, 0.25, 0.25 };
        CHECK(IsEmpty(ToCells(TerrainSpace, pastCenter, pastCenter)));
    }
    SECTION("A box before the center of the lowest cell is empty, not out of range")
    {
        const WorldPos beforeCenter{ (lowest + 0.25) * cellSize, 0.25, 0.25 };
        CHECK(IsEmpty(ToCells(TerrainSpace, beforeCenter, beforeCenter)));
    }
}

TEST_CASE("WorldBoxToCells fails for ends outside the range of cell coordinates", "[core][grid-space]")
{
    const double cellSize = TerrainSpace.CellSize;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    const double pastHighest = (static_cast<double>(std::numeric_limits<int32_t>::max()) + 1.0) * cellSize;
    const WorldPos origin{ 0.0, 0.0, 0.0 };

    const WorldPos outside = GENERATE_COPY(WorldPos{ nan, 0.0, 0.0 },
        WorldPos{ 0.0, 0.0, infinity },
        WorldPos{ 0.0, -infinity, 0.0 },
        WorldPos{ pastHighest, 0.0, 0.0 },
        WorldPos{ 0.0, 0.0, -pastHighest - cellSize },
        WorldPos{ 1e300, 0.0, 0.0 });
    CAPTURE(outside);

    const fudo::core::Result<CellBox> asMin = WorldBoxToCells(TerrainSpace, outside, origin);
    REQUIRE(asMin.HasError());
    CHECK(asMin.GetError().Code == ErrorCode::OutOfRange);
    const fudo::core::Result<CellBox> asMax = WorldBoxToCells(TerrainSpace, origin, outside);
    REQUIRE(asMax.HasError());
    CHECK(asMax.GetError().Code == ErrorCode::OutOfRange);
}

TEST_CASE("TryWorldToCell matches WorldToCell inside the range", "[core][grid-space]")
{
    const WorldPos inside = GENERATE(WorldPos{ 0.1, 0.2, 0.3 }, WorldPos{ -0.1, -2.6, 100.0 }, WorldPos{ 0.0, -0.0, 0.5 });
    CAPTURE(inside);
    const fudo::core::Result<CellCoord> cell = TryWorldToCell(TerrainSpace, inside);
    REQUIRE(cell.HasValue());
    CHECK(*cell == WorldToCell(TerrainSpace, inside));
}

TEST_CASE("TryWorldToCell fails for positions outside the range of cell coordinates", "[core][grid-space]")
{
    const double pastHighest = (static_cast<double>(std::numeric_limits<int32_t>::max()) + 1.0) * TerrainSpace.CellSize;
    const WorldPos outside = GENERATE_COPY(WorldPos{ std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0 },
        WorldPos{ 0.0, std::numeric_limits<double>::infinity(), 0.0 },
        WorldPos{ 0.0, 0.0, pastHighest });
    CAPTURE(outside);
    const fudo::core::Result<CellCoord> failed = TryWorldToCell(TerrainSpace, outside);
    REQUIRE(failed.HasError());
    CHECK(failed.GetError().Code == ErrorCode::OutOfRange);
}

TEST_CASE("IsChunkInCellRange accepts exactly the chunks whose cells fit in int32_t", "[core][grid-space]")
{
    const ChunkCoord first = CellToChunk(TerrainSpace, CellCoord{ std::numeric_limits<int32_t>::min(), 0, 0 });
    const ChunkCoord last = CellToChunk(TerrainSpace, CellCoord{ std::numeric_limits<int32_t>::max(), 0, 0 });
    CHECK(IsChunkInCellRange(TerrainSpace, ChunkCoord{ first.X, last.X, first.X }));
    CHECK_FALSE(IsChunkInCellRange(TerrainSpace, ChunkCoord{ first.X - 1, 0, 0 }));
    CHECK_FALSE(IsChunkInCellRange(TerrainSpace, ChunkCoord{ 0, last.X + 1, 0 }));
    CHECK_FALSE(IsChunkInCellRange(TerrainSpace, ChunkCoord{ 0, 0, last.X + 1 }));
}
