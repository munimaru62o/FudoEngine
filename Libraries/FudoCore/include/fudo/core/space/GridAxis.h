// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cmath>
#include <cstdint>

#include "fudo/core/base/Assert.h"

namespace fudo::core
{
// The conversions between positions, cells and chunks on one axis.
// GridSpace (X, Y, Z) and ColumnSpace (X, Y) apply them to each of their axes,
// so the rounding and the range checks are the same in both. Other code uses the functions of those spaces,
// except for AxisBlend at the end, which is for any code that blends the values of the cells around a position.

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

/** Whether every cell of a chunk fits in int32_t. */
[[nodiscard]] inline bool IsAxisChunkInCellRange(int32_t chunk, int32_t chunkShift)
{
    return chunk >= (INT32_MIN >> chunkShift) && chunk <= (INT32_MAX >> chunkShift);
}

/**
 * The first cell of a chunk.
 *
 * @warning A result outside int32_t is a bug and is caught by FUDO_ASSERT.
 */
[[nodiscard]] inline int32_t AxisChunkToCell(int32_t chunk, int32_t chunkShift)
{
    FUDO_ASSERT_MSG(IsAxisChunkInCellRange(chunk, chunkShift), "the chunk is outside the range of cell coordinates");
    return chunk * (int32_t{ 1 } << chunkShift);
}

/** The chunk that contains a cell (cell -1 is in chunk -1). */
[[nodiscard]] inline int32_t AxisCellToChunk(int32_t cell, int32_t chunkShift)
{
    // Arithmetic right shift, which rounds toward negative infinity.
    // (Right-shifting a negative value is arithmetic by definition since C++20.)
    return cell >> chunkShift;
}

/** The position of a cell inside its chunk, from 0 to 2^chunkShift - 1. */
[[nodiscard]] inline int32_t AxisCellToLocal(int32_t cell, int32_t chunkShift)
{
    // Masking a negative value gives the right result because C++20 integers are two's complement
    return cell & ((int32_t{ 1 } << chunkShift) - 1);
}
} // namespace detail

/**
 * @struct AxisBlend
 * @brief The two neighboring cells on one axis whose values are on either side of a position, and where the position is between them.
 *
 * To blend the values of a grid at a position, get one for each axis (see GetAxisBlend).
 */
struct AxisBlend
{
    /**
     * The cell whose value is at or before the position. The other cell is First + 1.
     * int64_t, since either of the two can be one outside int32_t at the ends of the range of cell coordinates.
     */
    int64_t First = 0;

    // double, although the values to blend are usually float: with a float here,
    // a step of the wind, which gets these for every face, was about 20% slower (measured with MSVC).

    /** Where the position is between the two values, from 0 (at First) to 1 (at First + 1). */
    double Fraction = 0.0;
};

/**
 * The two cells to blend for a position on one axis.
 *
 * @param offset Where in a cell its value is, from 0 (the side toward -) to 1 (the side toward +), e.g. 0.5 for a value at the center.
 * @warning A position outside the range of cell coordinates (including NaN and infinity) is a bug and is caught by FUDO_ASSERT.
 *          Check a position that may be outside with TryWorldToCell first.
 */
[[nodiscard]] inline AxisBlend GetAxisBlend(double value, double cellSize, double offset)
{
    const double position = value / cellSize - offset;
    const double first = std::floor(position);
    FUDO_ASSERT_MSG(first >= static_cast<double>(INT32_MIN) - 1.0 && first <= static_cast<double>(INT32_MAX),
        "the position is outside the range of cell coordinates");
    return AxisBlend{ static_cast<int64_t>(first), position - first };
}
} // namespace fudo::core
