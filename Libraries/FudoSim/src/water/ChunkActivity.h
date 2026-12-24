// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>

#include "fudo/core/space/Coord.h"

namespace fudo::sim::water
{
/**
 * @struct ChunkActivity
 * @brief What a step has to calculate in a chunk. See UpdateActivities.
 *
 * New chunks have flows until the next update. Set it to ChunkActivity{} too after something other than a step changed the flows.
 */
struct ChunkActivity
{
    /** Whether there is water in the chunk at the start of the step. */
    bool IsWet = true;

    /** Whether the flows that belong to the chunk (to the next column along +X or +Y) can be other than 0. If not, they are all 0. */
    bool HasFlows = true;

    /** Whether there can be flows on any side of its columns, also from the chunks before it. If not, its water does not change. */
    bool HasFlowsAround = true;

    // The same in the step before

    bool HadFlows = true;
    bool HadFlowsAround = true;
};

/**
 * Finds what a step has to calculate, from the water at its start.
 *
 * No water leaves a dry column, so a flow between two of them is always 0 after LimitFlow.
 * So a chunk has flows only if it or a chunk after it is wet, and leaving out the others changes no result.
 * Where the flows ended (HadFlows, but not HasFlows), the caller has to set them to 0, since the step before can have left some.
 *
 * @param isWet        Called as isWet(chunk) for each chunk.
 * @param getNeighbors Called as getNeighbors(chunk), for the core::ChunkNeighbors of a chunk. Not called for wet chunks.
 */
template <class IsWetFn, class GetNeighborsFn>
    requires std::predicate<IsWetFn&, int32_t> && std::invocable<GetNeighborsFn&, int32_t>
void UpdateActivities(std::span<ChunkActivity> activities, IsWetFn&& isWet, GetNeighborsFn&& getNeighbors)
{
    const int32_t count = static_cast<int32_t>(activities.size());
    const auto at = [activities](int32_t chunk) -> ChunkActivity& { return activities[static_cast<std::size_t>(chunk)]; };
    for (int32_t i = 0; i < count; ++i)
    {
        ChunkActivity& activity = at(i);
        activity.HadFlows = activity.HasFlows;
        activity.HadFlowsAround = activity.HasFlowsAround;
        activity.IsWet = std::invoke(isWet, i);
    }
    const auto isWetAt = [&at](const std::optional<int32_t>& chunk) { return chunk.has_value() && at(*chunk).IsWet; };
    for (int32_t i = 0; i < count; ++i)
    {
        at(i).HasFlows = at(i).IsWet || std::ranges::any_of(std::invoke(getNeighbors, i).Nexts, isWetAt);
    }
    const auto hasFlowsAt = [&at](const std::optional<int32_t>& chunk) { return chunk.has_value() && at(*chunk).HasFlows; };
    for (int32_t i = 0; i < count; ++i)
    {
        at(i).HasFlowsAround = at(i).HasFlows || std::ranges::any_of(std::invoke(getNeighbors, i).Befores, hasFlowsAt);
    }
}
} // namespace fudo::sim::water
