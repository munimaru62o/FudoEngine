// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include "fudo/core/base/Result.h"

/** The log category of the FudoRuntime module. */
DECLARE_LOG_CATEGORY_EXTERN(LogFudo, Log, All);

/** Logs a failure of the core, with what was being done. */
inline void LogFudoError(const TCHAR* action, const fudo::core::Error& error)
{
    UE_LOG(LogFudo,
        Error,
        TEXT("%s: %s (%s)"),
        action,
        error.Message != nullptr ? UTF8_TO_TCHAR(error.Message) : TEXT(""),
        UTF8_TO_TCHAR(fudo::core::ToString(error.Code)));
}
