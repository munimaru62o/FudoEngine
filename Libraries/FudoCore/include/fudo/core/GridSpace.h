// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cmath>
#include <cstdint>

#include "fudo/core/Api.h"
#include "fudo/core/Assert.h"
#include "fudo/core/CellBox.h"
#include "fudo/core/Coord.h"
#include "fudo/core/Result.h"

namespace fudo::core
{
/**
 * @struct GridSpace
 * @brief The size of the cells and chunks of one grid instance.
 *
 * Every grid instance (terrain, water, wind, heat, ...) has its own GridSpace, with these rules:
 * - The origin is the world origin for every instance (not a setting).
 * - CellSize (m) is a power of two, and a chunk has 2^ChunkShift cells per side.
 * So chunk boundaries of a coarse grid always lie on chunk boundaries of a finer grid
 * (e.g. terrain 0.5 m x 16 = 8 m and water 1 m x 8 = 8 m share the same boundaries).
 *
 * The values come from external data (UE settings, test code, ...). The core only checks them with Validate().
 * The functions in this file convert between world positions, cells and chunks.
 *
 * Usage:
 * @code
 * const GridSpace space{ 0.5, 4 };   // 0.5 m cells, 16 cells per chunk side
 * if (Validate(space).HasError()) { ... }
 *
 * const CellCoord cell = WorldToCell(space, pos);
 * const ChunkCoord chunk = CellToChunk(space, cell);
 * const int32_t index = LocalToIndex(space, CellToLocal(space, cell));   // The cell in its chunk's array
 * @endcode
 *
 * @note The default CellSize is intentionally invalid, so a GridSpace whose values were never set fails Validate().
 */
struct GridSpace
{
    /** The size of one cell (m). A power of two. */
    double CellSize = 0.0;

    /** A chunk has 2^ChunkShift cells per side. */
    int32_t ChunkShift = 0;
};

/** The smallest ChunkShift (1 cell per side). */
inline constexpr int32_t MinChunkShift = 0;

/**
 * The largest ChunkShift (1024 cells per side).
 * The index of a cell inside a chunk (x + (y << ChunkShift) + (z << 2 * ChunkShift)) must fit in int32_t,
 * which allows up to 1024 cells per side (2^30 cells per chunk).
 */
inline constexpr int32_t MaxChunkShift = 10;

/**
 * Checks the rules of GridSpace. Fails with ErrorCode::InvalidArgument if a value breaks them.
 *
 * Only limits that the calculations need are checked.
 * Which sizes make sense for a game (e.g. fine cells for a digging game) is up to the host,
 * which can restrict its own settings (e.g. ClampMin / ClampMax on a UE property).
 *
 * - CellSize: a positive power of two, up to 2^992.
 *   The upper limit keeps every world position finite: cell * CellSize with |cell| up to 2^31 must fit in double.
 * - ChunkShift: MinChunkShift to MaxChunkShift.
 *
 * @note Cell coordinates are int32_t, so finer cells cover a smaller world:
 *       the range from the origin is about CellSize * 2^31 (1 m: about 2,100,000 km, 1/1024 m: about 2,100 km).
 *       Converting a position outside that range is a bug and is caught by FUDO_ASSERT.
 */
[[nodiscard]] FUDO_CORE_API ValidationResult Validate(const GridSpace& space);

// The functions below are inline, because simulation loops call them for every cell.
// They expect a GridSpace that passed Validate().
//
// A cell covers [min corner, min corner + CellSize) on each axis:
// its min corner belongs to it, its max corner belongs to the next cell.
// So every position is in exactly one cell, with no gaps and no overlaps.
//
// Because CellSize is a power of two, dividing and multiplying by it is exact in floating point,
// except near the smallest representable values (subnormals), where a division can underflow.
// So a position exactly on a cell boundary is never pushed into the wrong cell by rounding,
// and the one underflow case that would be (see WorldAxisToCell) is handled explicitly.

[[nodiscard]] inline int32_t GetChunkSizeInCells(const GridSpace& space)
{
    return int32_t{ 1 } << space.ChunkShift;
}

[[nodiscard]] inline double GetChunkSizeInMeters(const GridSpace& space)
{
    return space.CellSize * static_cast<double>(GetChunkSizeInCells(space));
}

/** The number of cells in one chunk: (cells per side)^3. At most 2^30, so it fits in int32_t. */
[[nodiscard]] inline int32_t GetCellsPerChunk(const GridSpace& space)
{
    const int32_t size = GetChunkSizeInCells(space);
    return size * size * size;
}

namespace detail
{
/**
 * floor(value / cellSize), as a double that may be outside int32_t, or NaN for a NaN value.
 * The callers check it with IsInCellRange before converting it to int32_t.
 */
[[nodiscard]] inline double WorldAxisToCellUnchecked(double value, double cellSize)
{
    const double cell = std::floor(value / cellSize);

    // A tiny negative position (e.g. -denorm_min with CellSize 2) can underflow to -0.0 in the division,
    // and floor would then put it in cell 0, although it is below cell 0's min corner.
    // Only a quotient of zero can lose the sign this way: any other negative quotient floors to -1 or less.
    // A real zero (0.0 or -0.0) is not < 0.0, so it stays in cell 0.
    if (cell == 0.0 && value < 0.0) [[unlikely]]
    {
        return -1.0;
    }
    return cell;
}

/** Whether a whole number of cells fits in int32_t. False for NaN and infinity. */
[[nodiscard]] inline bool IsInCellRange(double cell)
{
    return cell >= static_cast<double>(INT32_MIN) && cell <= static_cast<double>(INT32_MAX);
}

/**
 * floor(value / cellSize) as an int32_t.
 *
 * @warning A result outside int32_t (including NaN and infinity) is a bug and is caught by FUDO_ASSERT.
 *          Converting such a result is undefined behavior when the asserts are compiled out,
 *          so a position from outside the program (e.g. Blueprint input) goes through TryWorldToCell instead.
 */
[[nodiscard]] inline int32_t WorldAxisToCell(double value, double cellSize)
{
    const double cell = WorldAxisToCellUnchecked(value, cellSize);
    FUDO_ASSERT_MSG(IsInCellRange(cell), "the position is outside the range of cell coordinates");
    return static_cast<int32_t>(cell);
}

/** value << shift, checking that the result fits in int32_t. */
[[nodiscard]] inline int32_t ShiftLeftChecked(int32_t value, int32_t shift)
{
    FUDO_ASSERT_MSG(value >= (INT32_MIN >> shift) && value <= (INT32_MAX >> shift), "the chunk is outside the range of cell coordinates");
    return value * (int32_t{ 1 } << shift);
}
} // namespace detail

/**
 * The cell that contains a world position (floor, also for negative positions: -0.1 m is in cell -1).
 *
 * @warning A position outside the range of cell coordinates (including NaN and infinity) is a bug
 *          and is caught by FUDO_ASSERT. Use TryWorldToCell for a position that may be outside.
 */
[[nodiscard]] inline CellCoord WorldToCell(const GridSpace& space, const WorldPos& pos)
{
    return CellCoord{
        detail::WorldAxisToCell(pos.X, space.CellSize),
        detail::WorldAxisToCell(pos.Y, space.CellSize),
        detail::WorldAxisToCell(pos.Z, space.CellSize),
    };
}

/**
 * WorldToCell for a position that may be outside the range of cell coordinates (e.g. from Blueprint input).
 * Fails with ErrorCode::OutOfRange for such a position, including NaN and infinity, in every build.
 */
[[nodiscard]] inline Result<CellCoord> TryWorldToCell(const GridSpace& space, const WorldPos& pos)
{
    const double x = detail::WorldAxisToCellUnchecked(pos.X, space.CellSize);
    const double y = detail::WorldAxisToCellUnchecked(pos.Y, space.CellSize);
    const double z = detail::WorldAxisToCellUnchecked(pos.Z, space.CellSize);
    if (!detail::IsInCellRange(x) || !detail::IsInCellRange(y) || !detail::IsInCellRange(z))
    {
        return MakeError(ErrorCode::OutOfRange, "the position is outside the range of cell coordinates");
    }
    return CellCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(z) };
}

namespace detail
{
/**
 * @struct CellRange
 * @brief The first and last cells on one axis, as doubles: they may be just outside int32_t when the range is empty.
 */
struct CellRange
{
    double First = 0.0;
    double Last = 0.0;
};

/**
 * The cells on one axis whose centers are inside [min, max] (m). First is above Last if there are none.
 * Returns false if an end is outside the range of cell coordinates (including NaN and infinity).
 */
[[nodiscard]] inline bool WorldRangeToCells(double min, double max, double cellSize, CellRange& range)
{
    const double minCell = WorldAxisToCellUnchecked(min, cellSize);
    const double maxCell = WorldAxisToCellUnchecked(max, cellSize);
    if (!IsInCellRange(minCell) || !IsInCellRange(maxCell))
    {
        return false;
    }

    // Found from the cell that contains each end, by comparing the end with that cell's center.
    // Both are exact: the center is (cell + 0.5) * cellSize, and cellSize is a power of two.
    // ceil(min / cellSize - 0.5) looks simpler, but subtracting 0.5 can round, e.g. for a tiny or negative quotient.
    // The steps to the next cell stay in double, since they can go one past int32_t (then the range is empty).
    range.First = min <= (minCell + 0.5) * cellSize ? minCell : minCell + 1.0;
    range.Last = max >= (maxCell + 0.5) * cellSize ? maxCell : maxCell - 1.0;
    return true;
}
} // namespace detail

/**
 * The cells whose centers are inside a world box from min to max (both included),
 * e.g. to turn a box placed in the editor or a collision shape into cells.
 * If no cell center is inside on some axis (e.g. for a box thinner than a cell), the box is empty (see IsEmpty).
 *
 * Fails with ErrorCode::OutOfRange if an end is outside the range of cell coordinates
 * (including NaN and infinity), in every build, so it can take a box from outside the program (e.g. Blueprint input).
 */
[[nodiscard]] inline Result<CellBox> WorldBoxToCells(const GridSpace& space, const WorldPos& min, const WorldPos& max)
{
    detail::CellRange x;
    detail::CellRange y;
    detail::CellRange z;
    if (!detail::WorldRangeToCells(min.X, max.X, space.CellSize, x) || !detail::WorldRangeToCells(min.Y, max.Y, space.CellSize, y)
        || !detail::WorldRangeToCells(min.Z, max.Z, space.CellSize, z))
    {
        return MakeError(ErrorCode::OutOfRange, "the box is outside the range of cell coordinates");
    }
    if (x.First > x.Last || y.First > y.Last || z.First > z.Last)
    {
        // First or Last may be one past int32_t here, so an empty box is returned without converting them
        return CellBox{ CellCoord{ 0, 0, 0 }, CellCoord{ -1, -1, -1 } };
    }
    // Every value is now between the ends' cells, which are in int32_t
    return CellBox{
        CellCoord{ static_cast<int32_t>(x.First), static_cast<int32_t>(y.First), static_cast<int32_t>(z.First) },
        CellCoord{ static_cast<int32_t>(x.Last), static_cast<int32_t>(y.Last), static_cast<int32_t>(z.Last) },
    };
}

/** The world position of a cell's min corner. */
[[nodiscard]] inline WorldPos CellToWorld(const GridSpace& space, const CellCoord& cell)
{
    return WorldPos{
        static_cast<double>(cell.X) * space.CellSize,
        static_cast<double>(cell.Y) * space.CellSize,
        static_cast<double>(cell.Z) * space.CellSize,
    };
}

/** The chunk that contains a cell (cell -1 is in chunk -1). */
[[nodiscard]] inline ChunkCoord CellToChunk(const GridSpace& space, const CellCoord& cell)
{
    // Arithmetic right shift, which rounds toward negative infinity.
    // (Right-shifting a negative value is arithmetic by definition since C++20.)
    return ChunkCoord{ cell.X >> space.ChunkShift, cell.Y >> space.ChunkShift, cell.Z >> space.ChunkShift };
}

/** The cell at a chunk's min corner. */
[[nodiscard]] inline CellCoord ChunkToCell(const GridSpace& space, const ChunkCoord& chunk)
{
    return CellCoord{
        detail::ShiftLeftChecked(chunk.X, space.ChunkShift),
        detail::ShiftLeftChecked(chunk.Y, space.ChunkShift),
        detail::ShiftLeftChecked(chunk.Z, space.ChunkShift),
    };
}

/**
 * The position of a cell inside its chunk, from 0 to 2^ChunkShift - 1 on each axis.
 * ChunkToCell(CellToChunk(c)) + CellToLocal(c) == c.
 */
[[nodiscard]] inline CellCoord CellToLocal(const GridSpace& space, const CellCoord& cell)
{
    // Masking a negative value gives the right result because C++20 integers are two's complement
    const int32_t mask = GetChunkSizeInCells(space) - 1;
    return CellCoord{ cell.X & mask, cell.Y & mask, cell.Z & mask };
}

namespace detail
{
// In a chunk's array, X changes fastest, then Y, then Z.
// One step in Y skips a row of 2^ChunkShift cells, one step in Z skips an XY layer of 2^(2 * ChunkShift) cells.
// Shifts instead of multiplications by the chunk size,
// because the size is only known at run time and the compiler cannot turn the multiplication into a shift.
[[nodiscard]] inline int32_t GetRowShift(const GridSpace& space)
{
    return space.ChunkShift;
}
[[nodiscard]] inline int32_t GetLayerShift(const GridSpace& space)
{
    return 2 * space.ChunkShift;
}
} // namespace detail

/**
 * The index of a cell in its chunk's array, from a position inside the chunk (as CellToLocal returns it).
 * index = x + y * (cells per row) + z * (cells per layer).
 * Every chunk array uses this order, so it is defined only here and in IndexToLocal.
 *
 * @warning A position outside the chunk is a bug and is caught by FUDO_ASSERT.
 */
[[nodiscard]] inline int32_t LocalToIndex(const GridSpace& space, const CellCoord& local)
{
    const int32_t size = GetChunkSizeInCells(space);
    FUDO_ASSERT_MSG(
        local.X >= 0 && local.X < size && local.Y >= 0 && local.Y < size && local.Z >= 0 && local.Z < size, "the position is outside the chunk");
    return local.X + (local.Y << detail::GetRowShift(space)) + (local.Z << detail::GetLayerShift(space));
}

/** The position inside a chunk of the cell at an index of the chunk's array (the inverse of LocalToIndex). */
[[nodiscard]] inline CellCoord IndexToLocal(const GridSpace& space, int32_t index)
{
    FUDO_ASSERT_MSG(index >= 0 && index < GetCellsPerChunk(space), "the index is outside the chunk");
    const int32_t mask = GetChunkSizeInCells(space) - 1;
    return CellCoord{ index & mask, (index >> detail::GetRowShift(space)) & mask, index >> detail::GetLayerShift(space) };
}

/** The chunk that contains a world position. */
[[nodiscard]] inline ChunkCoord WorldToChunk(const GridSpace& space, const WorldPos& pos)
{
    return CellToChunk(space, WorldToCell(space, pos));
}
} // namespace fudo::core
