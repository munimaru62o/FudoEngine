// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "Support/CoreStringMakers.h"
#include "fudo/core/space/BoxChunks.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"

using fudo::core::CellBox;
using fudo::core::CellCoord;
using fudo::core::ChunkCoord;
using fudo::core::EmptyCellBox;
using fudo::core::ForEachChunkInBox;
using fudo::core::GridSpace;

namespace
{
/** 4 cells per chunk side. */
constexpr GridSpace Space{ 1.0, 2 };

struct ChunkPart
{
    ChunkCoord Chunk;
    CellBox Local;
};

std::vector<ChunkPart> GetParts(const GridSpace& space, const CellBox& box)
{
    std::vector<ChunkPart> parts;
    ForEachChunkInBox(space, box, [&parts](const ChunkCoord& chunk, const CellBox& local) { parts.push_back(ChunkPart{ chunk, local }); });
    return parts;
}
} // namespace

TEST_CASE("ForEachChunkInBox gives the part of a box in one chunk", "[core][box-chunks]")
{
    const std::vector<ChunkPart> parts = GetParts(Space, CellBox{ CellCoord{ 5, 6, -3 }, CellCoord{ 6, 7, -2 } });
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].Chunk == ChunkCoord{ 1, 1, -1 });
    CHECK(parts[0].Local.Min == CellCoord{ 1, 2, 1 });
    CHECK(parts[0].Local.Max == CellCoord{ 2, 3, 2 });
}

TEST_CASE("ForEachChunkInBox covers every cell of a box once, chunk by chunk", "[core][box-chunks]")
{
    const CellBox box = GENERATE(CellBox{ CellCoord{ -5, -1, 0 }, CellCoord{ 6, 2, 0 } },
        CellBox{ CellCoord{ -4, -4, -4 }, CellCoord{ 3, 3, 3 } },
        CellBox{ CellCoord{ 3, -9, 2 }, CellCoord{ 4, -1, 9 } });
    CAPTURE(box.Min, box.Max);

    std::vector<CellCoord> cells;
    ChunkCoord before{};
    bool isFirst = true;
    for (const ChunkPart& part : GetParts(Space, box))
    {
        // Along X first, then Y, then Z
        if (!isFirst)
        {
            const auto toKey = [](const ChunkCoord& c) { return std::vector<int32_t>{ c.Z, c.Y, c.X }; };
            CHECK(toKey(before) < toKey(part.Chunk));
        }
        before = part.Chunk;
        isFirst = false;

        CHECK_FALSE(IsEmpty(part.Local));
        const CellCoord origin = ChunkToCell(Space, part.Chunk);
        for (int32_t z = part.Local.Min.Z; z <= part.Local.Max.Z; ++z)
        {
            for (int32_t y = part.Local.Min.Y; y <= part.Local.Max.Y; ++y)
            {
                for (int32_t x = part.Local.Min.X; x <= part.Local.Max.X; ++x)
                {
                    const CellCoord cell = origin + CellCoord{ x, y, z };
                    CHECK(cell.X >= box.Min.X);
                    CHECK(cell.X <= box.Max.X);
                    CHECK(cell.Y >= box.Min.Y);
                    CHECK(cell.Y <= box.Max.Y);
                    CHECK(cell.Z >= box.Min.Z);
                    CHECK(cell.Z <= box.Max.Z);
                    cells.push_back(cell);
                }
            }
        }
    }
    // Every cell of the box, and none twice (all are inside the box, so the count tells it)
    const std::size_t cellCount = static_cast<std::size_t>(box.Max.X - box.Min.X + 1)
        * static_cast<std::size_t>(box.Max.Y - box.Min.Y + 1)
        * static_cast<std::size_t>(box.Max.Z - box.Min.Z + 1);
    std::sort(cells.begin(), cells.end(), [](const CellCoord& a, const CellCoord& b) {
        return std::vector<int32_t>{ a.Z, a.Y, a.X } < std::vector<int32_t>{ b.Z, b.Y, b.X };
    });
    CHECK(std::adjacent_find(cells.begin(), cells.end()) == cells.end());
    CHECK(cells.size() == cellCount);
}

TEST_CASE("ForEachChunkInBox gives nothing for an empty box", "[core][box-chunks]")
{
    CHECK(GetParts(Space, EmptyCellBox).empty());
    CHECK(GetParts(Space, CellBox{ CellCoord{ 0, 0, 0 }, CellCoord{ 3, -1, 3 } }).empty());
}

TEST_CASE("ForEachChunkInBox works at the smallest and largest cell coordinates", "[core][box-chunks]")
{
    constexpr int32_t Lowest = std::numeric_limits<int32_t>::min();
    constexpr int32_t Highest = std::numeric_limits<int32_t>::max();
    const std::vector<ChunkPart> parts = GetParts(Space, CellBox{ CellCoord{ Lowest, Highest - 4, Lowest }, CellCoord{ Lowest, Highest, Lowest } });
    REQUIRE(parts.size() == 2);
    CHECK(parts[0].Chunk == ChunkCoord{ Lowest >> 2, (Highest >> 2) - 1, Lowest >> 2 });
    CHECK(parts[0].Local.Min == CellCoord{ 0, 3, 0 });
    CHECK(parts[0].Local.Max == CellCoord{ 0, 3, 0 });
    CHECK(parts[1].Chunk == ChunkCoord{ Lowest >> 2, Highest >> 2, Lowest >> 2 });
    CHECK(parts[1].Local.Min == CellCoord{ 0, 0, 0 });
    CHECK(parts[1].Local.Max == CellCoord{ 0, 3, 0 });
}
