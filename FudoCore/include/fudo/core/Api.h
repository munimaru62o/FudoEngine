#pragma once

// Export macro for the public API of FudoCore.
// Empty by default (static library in CMake). The UE side maps it to the UBT
// module macro in FudoEngine.Build.cs; the core never names UBT macros itself.
#ifndef FUDO_CORE_API
#define FUDO_CORE_API
#endif
