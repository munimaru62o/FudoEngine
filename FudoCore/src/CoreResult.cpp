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

    // Result is header-only. Instantiate it once here so that the header is also compiled with
    // the core settings (no exceptions, UE-compatible warnings as errors), not only with the
    // settings of the tests.
    template class Result<int>;
}
