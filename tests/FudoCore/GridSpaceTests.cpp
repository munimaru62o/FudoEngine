// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cmath>
#include <cstdint>
#include <limits>

#include "Support/CoreStringMakers.h"
#include "fudo/core/GridSpace.h"

using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::ErrorCode;
using fudo::core::GridSpace;
using fudo::core::WorldPos;

namespace
{
    // The provisional values for the first vertical slice
    constexpr GridSpace TerrainSpace{ 0.5, 4 };   // 0.5 m cells, 16^3 cells per chunk (8 m)
    constexpr GridSpace WaterSpace{ 1.0, 3 };     // 1 m cells, 8^3 cells per chunk (8 m)

    // Fine cells, as a digging game might use
    constexpr GridSpace FineSpace{ 1.0 / 16.0, 5 };   // 1/16 m cells, 32^3 cells per chunk (2 m)

    void CheckRejected(const GridSpace& space)
    {
        CAPTURE(space.CellSize, space.ChunkShift);
        const fudo::core::ValidationResult result = Validate(space);
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    }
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

TEST_CASE("CellToWorld gives the min corner, and WorldToCell maps it back", "[core][grid-space]")
{
    const GridSpace space = GENERATE(TerrainSpace, WaterSpace, FineSpace);
    CAPTURE(space.CellSize, space.ChunkShift);

    CHECK(CellToWorld(space, CellCoord{ 0, 0, 0 }) == WorldPos{ 0.0, 0.0, 0.0 });
    CHECK(CellToWorld(space, CellCoord{ -1, 2, -3 })
        == WorldPos{ -space.CellSize, 2.0 * space.CellSize, -3.0 * space.CellSize });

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
