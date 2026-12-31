// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>

namespace fudo::tests
{
/** Calls Step of a world or a module (e.g. water::Water) count times. */
template <class T>
void RunSteps(T& target, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
    {
        target.Step();
    }
}
} // namespace fudo::tests
