// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <vector>

namespace fudo::water
{
/** Sorts the values, and keeps each only once. */
template <class T>
void SortAndRemoveRepeated(std::vector<T>& values)
{
    std::ranges::sort(values);
    const auto repeated = std::ranges::unique(values);
    values.erase(repeated.begin(), repeated.end());
}
} // namespace fudo::water
