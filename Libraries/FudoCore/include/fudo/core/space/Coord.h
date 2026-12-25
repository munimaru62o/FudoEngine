// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>

#include "fudo/core/base/Assert.h"

namespace fudo::core
{
// The axes of the coordinates, for their operator[] and for the functions that take an axis (e.g. FaceStep).
// To do the same along every axis, loop up to AxisCount of the coordinate instead.

inline constexpr int32_t AxisX = 0;
inline constexpr int32_t AxisY = 1;
inline constexpr int32_t AxisZ = 2;

/**
 * @struct Vec3
 * @brief Three components (X, Y, Z) of type T, the base of the coordinate types shared by every grid instance.
 *
 * The coordinate types (WorldPos, CellCoord, ChunkCoord) are used by every grid instance (terrain, water, wind, heat, ...).
 * Units are meters, and the axes are the same as UE (Z-up, X forward, Y right).
 *
 * - WorldPos uses double, so precision does not degrade far from the origin.
 * - CellCoord / ChunkCoord use int32_t: even with 0.125 m cells, about +-268,000 km can be represented.
 * - Which grid a CellCoord belongs to is not part of the type.
 *   Conversions always take the GridSpace of that grid (see GridSpace.h).
 *
 * The operations are written once here and shared by every coordinate type.
 * Every operation is available to every coordinate type,
 * including some that mean little for a type (e.g. adding two WorldPos).
 * Keeping the template simple was preferred over restricting operations per tag.
 *
 * @tparam Tag Only makes the types distinct: CellCoord and ChunkCoord are both Vec3<..., int32_t>,
 *             but with different tags they are different types,
 *             so passing a ChunkCoord where a CellCoord is expected does not compile.
 * @tparam T   The component type. Must be arithmetic.
 */
template <class Tag, class T>
struct Vec3
{
    static_assert(std::is_arithmetic_v<T>, "Vec3 components must be arithmetic types");

    using ValueType = T;

    /** The number of components, for loops over the axes with operator[]. */
    static constexpr int32_t AxisCount = 3;

    friend bool operator==(const Vec3&, const Vec3&) = default;

    /** Adds offsets, e.g. for visiting neighbor cells or chunks. */
    friend constexpr Vec3 operator+(const Vec3& a, const Vec3& b) { return Vec3{ a.X + b.X, a.Y + b.Y, a.Z + b.Z }; }

    friend constexpr Vec3 operator-(const Vec3& a, const Vec3& b) { return Vec3{ a.X - b.X, a.Y - b.Y, a.Z - b.Z }; }

    // The component along an axis (AxisX, AxisY or AxisZ), e.g. to do the same along each axis in a loop.
    // Another axis is a bug (asserts), and gives Z then.

    [[nodiscard]] constexpr T& operator[](int32_t axis)
    {
        FUDO_ASSERT_MSG(axis >= 0 && axis < AxisCount, "the axis of a Vec3 must be 0, 1 or 2");
        return axis == 0 ? X : (axis == 1 ? Y : Z);
    }

    [[nodiscard]] constexpr const T& operator[](int32_t axis) const
    {
        FUDO_ASSERT_MSG(axis >= 0 && axis < AxisCount, "the axis of a Vec3 must be 0, 1 or 2");
        return axis == 0 ? X : (axis == 1 ? Y : Z);
    }

    /**
     * The two axes other than an axis, in increasing order (e.g. Y and Z for X), such as the axes across lines along it.
     * Another axis is a bug (asserts), and gives X and Z then.
     */
    [[nodiscard]] static constexpr std::array<int32_t, 2> GetOtherAxes(int32_t axis)
    {
        FUDO_ASSERT_MSG(axis >= 0 && axis < AxisCount, "the axis of a Vec3 must be 0, 1 or 2");
        return std::array<int32_t, 2>{ axis == 0 ? 1 : 0, axis == 2 ? 1 : 2 };
    }

    T X = T{};
    T Y = T{};
    T Z = T{};
};

// Only for floating-point components: the products of int32_t coordinates overflow easily

/** The dot product. With a vector of length 1, it is how far the other one goes in its direction. */
template <class Tag, std::floating_point T>
[[nodiscard]] constexpr T Dot(const Vec3<Tag, T>& a, const Vec3<Tag, T>& b)
{
    return a.X * b.X + a.Y * b.Y + a.Z * b.Z;
}

/** The cross product: at a right angle to both, and as long as the area of the parallelogram they span. */
template <class Tag, std::floating_point T>
[[nodiscard]] constexpr Vec3<Tag, T> Cross(const Vec3<Tag, T>& a, const Vec3<Tag, T>& b)
{
    return Vec3<Tag, T>{ a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X };
}

/**
 * @struct Vec2
 * @brief Two components (X, Y) of type T, the base of the coordinate types of grids of columns (see ColumnSpace).
 *
 * The same as Vec3, without Z.
 *
 * @tparam Tag Only makes the types distinct (see Vec3).
 * @tparam T   The component type. Must be arithmetic.
 */
template <class Tag, class T>
struct Vec2
{
    static_assert(std::is_arithmetic_v<T>, "Vec2 components must be arithmetic types");

    using ValueType = T;

    /** The number of components, for loops over the axes with operator[]. */
    static constexpr int32_t AxisCount = 2;

    friend bool operator==(const Vec2&, const Vec2&) = default;

    /** Adds offsets, e.g. for visiting neighbor columns or chunks. */
    friend constexpr Vec2 operator+(const Vec2& a, const Vec2& b) { return Vec2{ a.X + b.X, a.Y + b.Y }; }

    friend constexpr Vec2 operator-(const Vec2& a, const Vec2& b) { return Vec2{ a.X - b.X, a.Y - b.Y }; }

    // The component along an axis (AxisX or AxisY). Another axis is a bug (asserts), and gives Y then.

    [[nodiscard]] constexpr T& operator[](int32_t axis)
    {
        FUDO_ASSERT_MSG(axis >= 0 && axis < AxisCount, "the axis of a Vec2 must be 0 or 1");
        return axis == 0 ? X : Y;
    }

    [[nodiscard]] constexpr const T& operator[](int32_t axis) const
    {
        FUDO_ASSERT_MSG(axis >= 0 && axis < AxisCount, "the axis of a Vec2 must be 0 or 1");
        return axis == 0 ? X : Y;
    }

    T X = T{};
    T Y = T{};
};

// The tags of the coordinate types. They are never defined; they are only names.
struct WorldTag;
struct CellTag;
struct ChunkTag;
struct ColumnTag;
struct ColumnChunkTag;

/** A position in the world (m). */
using WorldPos = Vec3<WorldTag, double>;

/** The index of a cell in one grid instance. */
using CellCoord = Vec3<CellTag, int32_t>;

/** The index of a chunk in one grid instance. */
using ChunkCoord = Vec3<ChunkTag, int32_t>;

/** The index of a column in one grid of columns. */
using ColumnCoord = Vec2<ColumnTag, int32_t>;

/** The index of a chunk in one grid of columns. */
using ColumnChunkCoord = Vec2<ColumnChunkTag, int32_t>;

/**
 * Whether a component of a cell, chunk or column coordinate is within int32_t,
 * for a value calculated in int64_t since it may be past the end (e.g. one step from a coordinate).
 */
[[nodiscard]] constexpr bool IsInCoordRange(int64_t value)
{
    return value >= std::numeric_limits<int32_t>::min() && value <= std::numeric_limits<int32_t>::max();
}

/** A column or a chunk of columns from components calculated in int64_t, or std::nullopt if one of them is past int32_t (see IsInCoordRange). */
template <class CoordType>
    requires(std::same_as<typename CoordType::ValueType, int32_t> && CoordType::AxisCount == 2)
[[nodiscard]] constexpr std::optional<CoordType> TryMakeCoord(int64_t x, int64_t y)
{
    if (!IsInCoordRange(x) || !IsInCoordRange(y))
    {
        return std::nullopt;
    }
    return CoordType{ static_cast<int32_t>(x), static_cast<int32_t>(y) };
}

/**
 * @struct ChunkCoordHash
 * @brief Hash of a chunk coordinate (3D or of columns), for hash maps and sets keyed by chunk.
 *
 * @warning Use such a map or set only for looking chunks up. Its order depends on the standard library, so it must not affect results.
 */
struct ChunkCoordHash
{
    [[nodiscard]] std::size_t operator()(const ChunkCoord& coord) const noexcept
    {
        // The components are mixed (multiplied by a large odd constant), not just XORed:
        // with X ^ Y ^ Z, swapped or equal components collide ((1, 2, 0) and (2, 1, 0), (5, 5, 0) and (9, 9, 0)),
        // and chunks cluster around the origin, so such collisions would be common.
        // The last step folds the high bits into the low bits, which some standard libraries use to pick a bucket.
        std::uint64_t hash = static_cast<std::uint32_t>(coord.X);
        hash = hash * 0x9E3779B97F4A7C15ull + static_cast<std::uint32_t>(coord.Y);
        hash = hash * 0x9E3779B97F4A7C15ull + static_cast<std::uint32_t>(coord.Z);
        hash ^= hash >> 32;
        return static_cast<std::size_t>(hash);
    }

    [[nodiscard]] std::size_t operator()(const ColumnChunkCoord& coord) const noexcept { return (*this)(ChunkCoord{ coord.X, coord.Y, 0 }); }
};
} // namespace fudo::core
