#pragma once

#include "fudo/core/Api.h"

namespace fudo::core
{
    // How the FudoCore library itself was compiled.
    // The values are fixed when FudoCore's own .cpp is compiled, so callers built
    // with different settings (e.g. the tests, which use exceptions) still see the
    // settings of the library. Used to verify that the core build settings apply.
    struct BuildConfig
    {
        bool ExceptionsEnabled;
        bool RttiEnabled;
    };

    FUDO_CORE_API BuildConfig GetBuildConfig();
}
