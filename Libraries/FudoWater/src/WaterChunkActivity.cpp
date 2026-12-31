// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "WaterChunkActivity.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>

#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/Coord.h"

namespace fudo::water
{
void UpdateActivities(std::span<WaterChunkActivity> activities, core::FunctionRef<bool(int32_t)> isWet,
    core::FunctionRef<core::ChunkNeighbors<core::ColumnCoord::AxisCount>(int32_t)> getNeighbors)
{
    const int32_t count = static_cast<int32_t>(activities.size());
    for (int32_t i = 0; i < count; ++i)
    {
        WaterChunkActivity& activity = activities[i];
        activity.HadFlows = activity.HasFlows;
        activity.HadFlowsAround = activity.HasFlowsAround;
        activity.IsWet = isWet(i);
    }
    const auto isWetAt = [activities](const std::optional<int32_t>& chunk) { return chunk.has_value() && activities[*chunk].IsWet; };
    for (int32_t i = 0; i < count; ++i)
    {
        activities[i].HasFlows = activities[i].IsWet || std::ranges::any_of(getNeighbors(i).Nexts, isWetAt);
    }
    const auto hasFlowsAt = [activities](const std::optional<int32_t>& chunk) { return chunk.has_value() && activities[*chunk].HasFlows; };
    for (int32_t i = 0; i < count; ++i)
    {
        activities[i].HasFlowsAround = activities[i].HasFlows || std::ranges::any_of(getNeighbors(i).Befores, hasFlowsAt);
    }
}
} // namespace fudo::water
