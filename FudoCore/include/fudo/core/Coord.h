// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// Coordinate types shared by every grid instance (terrain, water, wind, heat, ...).
// Units are meters, and the axes are the same as UE (Z-up, X forward, Y right).
//
// - WorldPos uses double, so precision does not degrade far from the origin.
// - CellCoord / ChunkCoord use int32_t: even with 0.125 m cells, about +-268,000 km can be represented.
// - Which grid a CellCoord belongs to is not part of the type.
//   Conversions always take the GridSpace of that grid (see GridSpace.h).

namespace fudo::core
{
    // Three components (X, Y, Z) of type T.
    // The operations are written once here and shared by every coordinate type.
    //
    // Tag only makes the types distinct: CellCoord and ChunkCoord are both Vec3<..., int32_t>,
    // but with different tags they are different types,
    // so passing a ChunkCoord where a CellCoord is expected does not compile.
    // The tags are never defined; they are only names.
    //
    // Every operation is available to every coordinate type,
    // including some that mean little for a type (e.g. adding two WorldPos).
    // Keeping the template simple was preferred over restricting operations per tag.
    template <class Tag, class T>
    struct Vec3
    {
        static_assert(std::is_arithmetic_v<T>, "Vec3 components must be arithmetic types");

        using ValueType = T;

        T X = T{};
        T Y = T{};
        T Z = T{};

        friend bool operator==(const Vec3&, const Vec3&) = default;

        // Offsets, e.g. for visiting neighbor cells or chunks
        friend constexpr Vec3 operator+(const Vec3& a, const Vec3& b)
        {
            return Vec3{ a.X + b.X, a.Y + b.Y, a.Z + b.Z };
        }

        friend constexpr Vec3 operator-(const Vec3& a, const Vec3& b)
        {
            return Vec3{ a.X - b.X, a.Y - b.Y, a.Z - b.Z };
        }
    };

    struct WorldTag;
    struct CellTag;
    struct ChunkTag;

    // A position in the world (m)
    using WorldPos = Vec3<WorldTag, double>;

    // The index of a cell in one grid instance
    using CellCoord = Vec3<CellTag, int32_t>;

    // The index of a chunk in one grid instance
    using ChunkCoord = Vec3<ChunkTag, int32_t>;

    namespace detail
    {
        // Hash of a chunk coordinate, for the core's hash maps keyed by chunk (looking chunks up only).
        // The core never uses hash values for an order that affects results.
        //
        // The components are mixed (multiplied by a large odd constant), not just XORed:
        // with X ^ Y ^ Z, swapped or equal components collide ((1, 2, 0) and (2, 1, 0), (5, 5, 0) and (9, 9, 0)),
        // and chunks cluster around the origin, so such collisions would be common.
        // The last step folds the high bits into the low bits, which some standard libraries use to pick a bucket.
        struct ChunkCoordHash
        {
            [[nodiscard]] std::size_t operator()(const ChunkCoord& coord) const noexcept
            {
                std::uint64_t hash = static_cast<std::uint32_t>(coord.X);
                hash = hash * 0x9E3779B97F4A7C15ull + static_cast<std::uint32_t>(coord.Y);
                hash = hash * 0x9E3779B97F4A7C15ull + static_cast<std::uint32_t>(coord.Z);
                hash ^= hash >> 32;
                return static_cast<std::size_t>(hash);
            }
        };
    }
}
