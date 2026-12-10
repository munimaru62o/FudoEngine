// Compiles Result.h with the core settings (see tests/CMakeLists.txt).
// An explicit instantiation compiles every member function of the class template.

#include "fudo/core/Result.h"

template class fudo::core::Result<int>;
