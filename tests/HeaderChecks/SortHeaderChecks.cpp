// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <vector>

#include "fudo/core/base/Sort.h"

// Compiles Sort.h with the core settings (see tests/CMakeLists.txt).

template void fudo::core::SortAndRemoveRepeated<int>(std::vector<int>&);
