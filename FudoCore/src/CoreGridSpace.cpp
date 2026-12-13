// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/core/GridSpace.h"

#include <cmath>
#include <cstdint>
#include <limits>

namespace fudo::core
{
    namespace
    {
        // A positive, finite power of two (..., 0.25, 0.5, 1, 2, 4, ...).
        // frexp splits value into mantissa * 2^exponent with the mantissa in [0.5, 1),
        // so a power of two is exactly the case where the mantissa is 0.5.
        bool IsPowerOfTwo(double value)
        {
            if (!std::isfinite(value) || value <= 0.0)
            {
                return false;
            }
            int exponent = 0;
            return std::frexp(value, &exponent) == 0.5;
        }

        // CellToWorld returns cell * CellSize, so every cell coordinate times CellSize must stay finite.
        // The largest magnitude of a cell coordinate is |INT32_MIN| = 2^31 (INT32_MAX is only 2^31 - 1).
        // Negate after converting to double: -INT32_MIN does not fit in int32_t.
        // For a power of two this allows CellSize up to 2^992.
        // Chunk sizes (at most 2^MaxChunkShift cells) are covered too.
        bool IsCellSizeSmallEnough(double cellSize)
        {
            const double maxCellMagnitude = -static_cast<double>(std::numeric_limits<int32_t>::min());
            return std::isfinite(cellSize * maxCellMagnitude);
        }
    }

    ValidationResult Validate(const GridSpace& space)
    {
        if (!IsPowerOfTwo(space.CellSize))
        {
            return MakeError(ErrorCode::InvalidArgument, "GridSpace::CellSize must be a positive power of two");
        }
        if (!IsCellSizeSmallEnough(space.CellSize))
        {
            return MakeError(ErrorCode::InvalidArgument, "GridSpace::CellSize is too large for the range of cell coordinates");
        }
        if (space.ChunkShift < MinChunkShift || space.ChunkShift > MaxChunkShift)
        {
            return MakeError(ErrorCode::InvalidArgument, "GridSpace::ChunkShift must be between 0 and 10");
        }
        return MakeSuccess();
    }
}
