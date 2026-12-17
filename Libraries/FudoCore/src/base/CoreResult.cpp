// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/core/base/Result.h"

namespace fudo::core
{
const char* ToString(ErrorCode code)
{
    switch (code)
    {
        case ErrorCode::InvalidArgument: return "InvalidArgument";
        case ErrorCode::OutOfRange:      return "OutOfRange";
        case ErrorCode::AlreadyExists:   return "AlreadyExists";
        case ErrorCode::InvalidData:     return "InvalidData";
    }
    return "Unknown";
}
} // namespace fudo::core
