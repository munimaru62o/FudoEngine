// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

/**
 * @def FUDO_SIM_API
 * @brief Export macro for the public API of FudoSim.
 *
 * Empty by default (static library in CMake). The UE side maps it to the UBT
 * module macro in FudoEngine.Build.cs; the core never names UBT macros itself.
 */
#ifndef FUDO_SIM_API
    #define FUDO_SIM_API
#endif
