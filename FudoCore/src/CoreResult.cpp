#include "fudo/core/Result.h"

namespace fudo::core
{
    const char* ToString(ErrorCode code)
    {
        switch (code)
        {
        case ErrorCode::InvalidArgument: return "InvalidArgument";
        case ErrorCode::OutOfRange:      return "OutOfRange";
        case ErrorCode::AlreadyExists:   return "AlreadyExists";
        }
        return "Unknown";
    }
}
