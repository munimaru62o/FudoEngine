// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>

#include "fudo/core/base/Assert.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridAxis.h"
#include "fudo/core/space/GridSpace.h"

namespace fudo::core
{
/**
 * @struct ColumnBox
 * @brief A rectangle of columns from Min to Max, with both ends included. It has no columns if Min is above Max on X or Y (see IsEmpty).
 */
struct ColumnBox
{
    ColumnCoord Min;
    ColumnCoord Max;
};

/** A rectangle with no columns, like EmptyCellBox. Check for one with IsEmpty, not by comparing with this. */
inline constexpr ColumnBox EmptyColumnBox{ ColumnCoord{ 0, 0 }, ColumnCoord{ -1, -1 } };

/** Whether the rectangle has no columns: Min is above Max on X or Y. */
[[nodiscard]] constexpr bool IsEmpty(const ColumnBox& box)
{
    return box.Min.X > box.Max.X || box.Min.Y > box.Max.Y;
}

/**
 * The number of columns of the rectangle. An empty rectangle has 0.
 *
 * @warning A rectangle with more columns than int64_t holds (nearly the whole range on both X and Y) is a bug
 *          and is caught by FUDO_ASSERT. If the program goes on after the assert (e.g. in a build without asserts),
 *          the largest int64_t is returned.
 */
[[nodiscard]] constexpr int64_t GetColumnCount(const ColumnBox& box)
{
    if (IsEmpty(box))
    {
        return 0;
    }
    // Each side fits in int64_t (at most 2^32 columns), but their product may not (up to 2^64)
    const int64_t sizeX = int64_t{ box.Max.X } - box.Min.X + 1;
    const int64_t sizeY = int64_t{ box.Max.Y } - box.Min.Y + 1;
    const bool fits = sizeX <= std::numeric_limits<int64_t>::max() / sizeY;
    FUDO_ASSERT_MSG(fits, "the rectangle has more columns than int64_t holds");
    if (!fits)
    {
        // Not the product, which would overflow (undefined behavior)
        return std::numeric_limits<int64_t>::max();
    }
    return sizeX * sizeY;
}

/**
 * Calls fn(column) for every column of the rectangle, along X first, then Y. Nothing is called for an empty rectangle.
 * A rectangle can end at the largest column coordinate.
 */
template <class Fn>
    requires std::invocable<Fn&, const ColumnCoord&>
void ForEachColumnInBox(const ColumnBox& box, Fn&& fn)
{
    // Without this, a rectangle empty only on X would still run the Y loop, up to 2^32 times
    if (IsEmpty(box))
    {
        return;
    }
    // int64_t, so the loops end at the largest coordinate too
    for (int64_t y = box.Min.Y; y <= box.Max.Y; ++y)
    {
        for (int64_t x = box.Min.X; x <= box.Max.X; ++x)
        {
            std::invoke(fn, ColumnCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) });
        }
    }
}

/**
 * @struct ColumnSpace
 * @brief The size of the columns and chunks of a grid that has one value per column (X, Y), seen from above.
 *
 * It is for fields without a height of their own, e.g. the depth of surface water or the height of the ground.
 * The rules are the same as GridSpace's, so a column covers the cells with the same X and Y
 * of a GridSpace with the same CellSize, and chunk boundaries line up in the same way.
 *
 * The functions below are the same as GridSpace's, without Z. The grid and its views are shared too:
 * @code
 * const ColumnSpace space{ 1.0, 3 };   // 1 m columns, 8 x 8 columns per chunk
 * DenseChunkedGrid<float, ColumnSpace> depths(space);
 * depths.CreateChunk(ColumnChunkCoord{ 0, 0 }, 0.0f);
 * depths.Set(WorldToCell(space, pos), 0.5f);   // Any height of pos gives the same column
 * @endcode
 *
 * @note The default CellSize is intentionally invalid, so a ColumnSpace whose values were never set fails Validate().
 */
struct ColumnSpace
{
    /** The coordinates of this space, for templates that take a space (DenseChunkedGrid, ChunkView). */
    using CellCoordType = ColumnCoord;
    using ChunkCoordType = ColumnChunkCoord;
    using CellBoxType = ColumnBox;

    /** The size of one column along X and Y (m). A power of two. */
    double CellSize = 0.0;

    /** A chunk has 2^ChunkShift columns per side. */
    int32_t ChunkShift = 0;
};

/**
 * @struct ColumnChunkBox
 * @brief A rectangle of chunks of columns from Min to Max, with both ends included. It has no chunks if Min is above Max on X or Y.
 */
struct ColumnChunkBox
{
    ColumnChunkCoord Min;
    ColumnChunkCoord Max;
};

/**
 * Calls fn(chunk) for every chunk of the rectangle, along X first, then Y. Nothing is called for an empty rectangle.
 * A rectangle can end at the largest chunk coordinate.
 */
template <class Fn>
    requires std::invocable<Fn&, const ColumnChunkCoord&>
void ForEachColumnChunkInBox(const ColumnChunkBox& box, Fn&& fn)
{
    // Without this, a rectangle empty only on X would still run the Y loop, up to 2^32 times
    if (box.Min.X > box.Max.X || box.Min.Y > box.Max.Y)
    {
        return;
    }
    // int64_t, so the loops end at the largest coordinate too
    for (int64_t y = box.Min.Y; y <= box.Max.Y; ++y)
    {
        for (int64_t x = box.Min.X; x <= box.Max.X; ++x)
        {
            std::invoke(fn, ColumnChunkCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) });
        }
    }
}

/** Checks the same rules as for a GridSpace with the same values. */
[[nodiscard]] inline ValidationResult Validate(const ColumnSpace& space)
{
    return Validate(GridSpace{ space.CellSize, space.ChunkShift });
}

// The functions below expect a ColumnSpace that passed Validate().

[[nodiscard]] inline int32_t GetChunkSizeInCells(const ColumnSpace& space)
{
    return int32_t{ 1 } << space.ChunkShift;
}

[[nodiscard]] inline double GetChunkSizeInMeters(const ColumnSpace& space)
{
    return space.CellSize * static_cast<double>(GetChunkSizeInCells(space));
}

/** The number of columns in one chunk: (columns per side)^2. */
[[nodiscard]] inline int32_t GetCellsPerChunk(const ColumnSpace& space)
{
    const int32_t size = GetChunkSizeInCells(space);
    return size * size;
}

/** The area of one column seen from above (m^2), e.g. to convert between a volume and a depth. */
[[nodiscard]] inline double GetCellArea(const ColumnSpace& space)
{
    return space.CellSize * space.CellSize;
}

/**
 * The column that contains a world position (floor). The height of the position is not used.
 *
 * @warning A position whose X or Y is outside the range of column coordinates (including NaN and infinity) is a bug
 *          and is caught by FUDO_ASSERT. Use TryWorldToCell for a position that may be outside.
 */
[[nodiscard]] inline ColumnCoord WorldToCell(const ColumnSpace& space, const WorldPos& pos)
{
    return ColumnCoord{ detail::WorldAxisToCell(pos.X, space.CellSize), detail::WorldAxisToCell(pos.Y, space.CellSize) };
}

/**
 * WorldToCell for a position that may be outside the range of column coordinates (e.g. from Blueprint input).
 * Fails with ErrorCode::OutOfRange if X or Y is outside, including NaN and infinity, in every build.
 */
[[nodiscard]] inline Result<ColumnCoord> TryWorldToCell(const ColumnSpace& space, const WorldPos& pos)
{
    const double x = detail::WorldAxisToCellUnchecked(pos.X, space.CellSize);
    const double y = detail::WorldAxisToCellUnchecked(pos.Y, space.CellSize);
    if (!detail::IsInCellRange(x) || !detail::IsInCellRange(y))
    {
        return MakeError(ErrorCode::OutOfRange, "the position is outside the range of column coordinates");
    }
    return ColumnCoord{ static_cast<int32_t>(x), static_cast<int32_t>(y) };
}

/** The world position at the center of a column, at a height (m). */
[[nodiscard]] inline WorldPos CellToWorldCenter(const ColumnSpace& space, const ColumnCoord& column, double height)
{
    return WorldPos{ (column.X + 0.5) * space.CellSize, (column.Y + 0.5) * space.CellSize, height };
}

/** The chunk that contains a column (column -1 is in chunk -1). */
[[nodiscard]] inline ColumnChunkCoord CellToChunk(const ColumnSpace& space, const ColumnCoord& column)
{
    return ColumnChunkCoord{ detail::AxisCellToChunk(column.X, space.ChunkShift), detail::AxisCellToChunk(column.Y, space.ChunkShift) };
}

/** Whether every column of a chunk has coordinates that fit in int32_t, e.g. to check a chunk from settings. */
[[nodiscard]] inline bool IsChunkInCellRange(const ColumnSpace& space, const ColumnChunkCoord& chunk)
{
    return detail::IsAxisChunkInCellRange(chunk.X, space.ChunkShift) && detail::IsAxisChunkInCellRange(chunk.Y, space.ChunkShift);
}

/**
 * The column at a chunk's min corner.
 *
 * @warning A chunk that fails IsChunkInCellRange is a bug and is caught by FUDO_ASSERT.
 */
[[nodiscard]] inline ColumnCoord ChunkToCell(const ColumnSpace& space, const ColumnChunkCoord& chunk)
{
    return ColumnCoord{ detail::AxisChunkToCell(chunk.X, space.ChunkShift), detail::AxisChunkToCell(chunk.Y, space.ChunkShift) };
}

/**
 * The chunks that cover a world box from min to max, e.g. to turn an area placed in an editor into chunks.
 * Chunks are whole, so they usually reach past the box. A side of the box on the boundary between two chunks does not add the chunk outside.
 * The heights are not used.
 *
 * Fails with ErrorCode::InvalidArgument if min is above max on X or Y,
 * or with ErrorCode::OutOfRange if a chunk would be outside the range of column coordinates (including NaN and infinity), in every build.
 */
[[nodiscard]] inline Result<ColumnChunkBox> WorldBoxToChunks(const ColumnSpace& space, const WorldPos& min, const WorldPos& max)
{
    if (min.X > max.X || min.Y > max.Y)
    {
        return MakeError(ErrorCode::InvalidArgument, "the box has min above max on an axis");
    }

    const double chunkSize = GetChunkSizeInMeters(space);
    const auto getFirst = [chunkSize](double minValue) { return detail::WorldAxisToCellUnchecked(minValue, chunkSize); };
    const auto getLast = [chunkSize](double maxValue, double first) {
        const double last = detail::WorldAxisToCellUnchecked(maxValue, chunkSize);
        // A box that ends exactly at the start of a chunk does not reach into it, unless it has no width there
        return last > first && last * chunkSize == maxValue ? last - 1.0 : last;
    };
    const double firstX = getFirst(min.X);
    const double firstY = getFirst(min.Y);
    const double lastX = getLast(max.X, firstX);
    const double lastY = getLast(max.Y, firstY);
    const auto isInRange = [&space](double chunk) {
        return detail::IsInCellRange(chunk) && detail::IsAxisChunkInCellRange(static_cast<int32_t>(chunk), space.ChunkShift);
    };
    if (!isInRange(firstX) || !isInRange(firstY) || !isInRange(lastX) || !isInRange(lastY))
    {
        return MakeError(ErrorCode::OutOfRange, "the box is outside the range of column coordinates");
    }
    return ColumnChunkBox{
        ColumnChunkCoord{ static_cast<int32_t>(firstX), static_cast<int32_t>(firstY) },
        ColumnChunkCoord{ static_cast<int32_t>(lastX), static_cast<int32_t>(lastY) },
    };
}

/**
 * The columns whose centers are inside a world box from min to max (both included), seen from above (the heights are not used),
 * e.g. to turn an area placed in an editor into columns. The same as WorldBoxToCells of a GridSpace, without Z.
 * If no column center is inside on X or Y, the rectangle is empty (see IsEmpty).
 *
 * Fails with ErrorCode::OutOfRange if an end is outside the range of column coordinates (including NaN and infinity), in every build.
 */
[[nodiscard]] inline Result<ColumnBox> WorldBoxToCells(const ColumnSpace& space, const WorldPos& min, const WorldPos& max)
{
    detail::CellRange x;
    detail::CellRange y;
    const bool isXInRange = detail::WorldRangeToCells(min.X, max.X, space.CellSize, x);
    const bool isYInRange = detail::WorldRangeToCells(min.Y, max.Y, space.CellSize, y);
    if (!isXInRange || !isYInRange)
    {
        return MakeError(ErrorCode::OutOfRange, "the box is outside the range of column coordinates");
    }
    if (x.First > x.Last || y.First > y.Last)
    {
        // First or Last may be one past int32_t here, as in WorldBoxToCells of a GridSpace
        return EmptyColumnBox;
    }
    return ColumnBox{
        ColumnCoord{ static_cast<int32_t>(x.First), static_cast<int32_t>(y.First) },
        ColumnCoord{ static_cast<int32_t>(x.Last), static_cast<int32_t>(y.Last) },
    };
}

/**
 * The position of a column inside its chunk, from 0 to 2^ChunkShift - 1 on each axis.
 * ChunkToCell(CellToChunk(c)) + CellToLocal(c) == c.
 */
[[nodiscard]] inline ColumnCoord CellToLocal(const ColumnSpace& space, const ColumnCoord& column)
{
    return ColumnCoord{ detail::AxisCellToLocal(column.X, space.ChunkShift), detail::AxisCellToLocal(column.Y, space.ChunkShift) };
}

/**
 * The index of a column in its chunk's array, from a position inside the chunk (as CellToLocal returns it).
 * X changes fastest, as in GridSpace's order. The order is defined only here and in the functions below.
 *
 * @warning A position outside the chunk is a bug and is caught by FUDO_ASSERT.
 */
[[nodiscard]] inline int32_t LocalToIndex(const ColumnSpace& space, const ColumnCoord& local)
{
    const int32_t size = GetChunkSizeInCells(space);
    FUDO_ASSERT_MSG(local.X >= 0 && local.X < size && local.Y >= 0 && local.Y < size, "the position is outside the chunk");
    return local.X + (local.Y << space.ChunkShift);
}

/** The position inside a chunk of the column at an index of the chunk's array (the inverse of LocalToIndex). */
[[nodiscard]] inline ColumnCoord IndexToLocal(const ColumnSpace& space, int32_t index)
{
    FUDO_ASSERT_MSG(index >= 0 && index < GetCellsPerChunk(space), "the index is outside the chunk");
    const int32_t mask = GetChunkSizeInCells(space) - 1;
    return ColumnCoord{ index & mask, index >> space.ChunkShift };
}

/** How much the index of LocalToIndex grows with one step along an axis (AxisX or AxisY), inside the chunk. */
[[nodiscard]] inline int32_t GetIndexStride(const ColumnSpace& space, int32_t axis)
{
    FUDO_ASSERT_MSG(axis >= 0 && axis < ColumnCoord::AxisCount, "the axis must be 0 or 1");
    return int32_t{ 1 } << (axis * space.ChunkShift);
}

/**
 * Calls fn(index, local) for every column of a chunk, in the order of LocalToIndex:
 * its index in the chunk's array, and its position inside the chunk (see ForEachCellInChunk).
 */
template <class Fn>
    requires std::invocable<Fn&, std::size_t, const ColumnCoord&>
void ForEachColumnInChunk(const ColumnSpace& space, Fn&& fn)
{
    const int32_t size = GetChunkSizeInCells(space);
    std::size_t index = 0;
    for (int32_t y = 0; y < size; ++y)
    {
        for (int32_t x = 0; x < size; ++x, ++index)
        {
            std::invoke(fn, index, ColumnCoord{ x, y });
        }
    }
}
} // namespace fudo::core
