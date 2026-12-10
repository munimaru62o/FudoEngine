#include "fudo/core/GridSpace.h"

#include <cmath>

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
    }

    ValidationResult Validate(const GridSpace& space)
    {
        if (!IsPowerOfTwo(space.CellSize))
        {
            return MakeError(ErrorCode::InvalidArgument, "GridSpace::CellSize must be a positive power of two");
        }
        if (space.ChunkShift < MinChunkShift || space.ChunkShift > MaxChunkShift)
        {
            return MakeError(ErrorCode::InvalidArgument, "GridSpace::ChunkShift must be between 0 and 10");
        }
        return {};
    }
}
