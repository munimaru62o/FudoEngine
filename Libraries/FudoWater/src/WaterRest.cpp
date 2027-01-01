// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "WaterRest.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace fudo::water
{
namespace
{
/** Long enough that water does not come to rest at the moment when a wave turns around (s). */
constexpr double SecondsToRest = 1.0;

/** The flows of a chunk that was woken up are only known after a step calculated them, so it must not rest in that step. */
constexpr int32_t MinStepsToRest = 2;

/**
 * The longest time that a chunk rests next to one that does not, as a multiple of the time that brings it to rest.
 * While awake for that time, a chunk lets those around it count it. They are at most 6 (see WaterChunkActivity::HasFlowsAround),
 * so this has to be well above 6. Otherwise still chunks would keep waking each other up.
 */
constexpr int32_t MaxRestingFactor = 10;

/** For very short steps. MaxRestingFactor times as many are still far below the limit of int32_t. */
constexpr double MaxStepsToRest = 1.0e8;

int32_t CountStepsToRest(double stepSeconds)
{
    const double steps = std::min(std::ceil(SecondsToRest / stepSeconds), MaxStepsToRest);
    return std::max(static_cast<int32_t>(steps), MinStepsToRest);
}
} // namespace

WaterRest::WaterRest(double stepSeconds)
    : StepsToRest(CountStepsToRest(stepSeconds))
    , MaxRestingSteps(MaxRestingFactor * StepsToRest)
{
}

void WaterRest::AddChunk()
{
    CalmSteps.push_back(0);
    FlowingChunks.push_back(false);
}

void WaterRest::Update(core::FunctionRef<bool(int32_t)> isFlowing, core::FunctionRef<bool(int32_t)> isCalculated,
    core::FunctionRef<core::ChunkNeighbors<core::ColumnCoord::AxisCount>(int32_t)> getNeighbors)
{
    const int32_t count = static_cast<int32_t>(CalmSteps.size());
    for (int32_t i = 0; i < count; ++i)
    {
        FlowingChunks[static_cast<std::size_t>(i)] = isFlowing(i);
    }
    const auto isFlowingAt = [this](const std::optional<int32_t>& chunk) {
        return chunk.has_value() && FlowingChunks[static_cast<std::size_t>(*chunk)];
    };
    for (int32_t i = 0; i < count; ++i)
    {
        // The flows into the chunk from the ones before it belong to those
        if (FlowingChunks[static_cast<std::size_t>(i)] || std::ranges::any_of(getNeighbors(i).Befores, isFlowingAt))
        {
            WakeUp(i);
            continue;
        }
        if (IsResting(i) && !isCalculated(i))
        {
            continue;
        }
        int32_t& calmSteps = CalmSteps[static_cast<std::size_t>(i)];
        ++calmSteps;
        if (calmSteps >= StepsToRest + MaxRestingSteps)
        {
            WakeUp(i);
        }
    }
}
} // namespace fudo::water
