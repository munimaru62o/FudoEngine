// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

namespace fudo::core
{
/**
 * @struct BuildConfig
 * @brief How the FudoCore library itself was compiled.
 *
 * Used to verify that the core build settings apply.
 */
struct BuildConfig
{
    bool ExceptionsEnabled;
    bool RttiEnabled;
};

// Only the tests use it, so it is not exported to the host (no FUDO_CORE_API)

/**
 * The settings FudoCore was compiled with.
 * The values are fixed when FudoCore's own .cpp is compiled, so callers built with different settings
 * (e.g. the tests, which use exceptions) still see the settings of the library.
 */
BuildConfig GetBuildConfig();
} // namespace fudo::core
