// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "WaterfallFinder.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/FaceStep.h"
#include "fudo/water/WaterVelocity.h"
#include "lower/LowerWaterLayers.h"

namespace fudo::water
{
namespace
{
/** The waterfall through a pipe, or std::nullopt if the water does not fall at least minDrop there. */
std::optional<Waterfall> FindWaterfall(const WaterGrids& grids, const LowerWaterLayers& layers, const Pipe& pipe, float minDrop)
{
    const bool isAlongAxis = pipe.Flow > 0.0f;
    const LayerId& upper = isAlongAxis ? pipe.From : pipe.To;
    const LayerId& lower = isAlongAxis ? pipe.To : pipe.From;
    const float edgeHeight = layers.GetSpace(grids, upper).Floor;
    const float lowerLevel = layers.GetSpace(grids, lower).Floor + layers.GetDepth(grids, lower);
    // A drop below 0 is no fall: the water of the lower column covers the edge
    if (!(edgeHeight - lowerLevel >= std::max(minDrop, 0.0f)))
    {
        return std::nullopt;
    }

    const core::ColumnSpace& space = grids.Depths.GetSpace();
    const HeightRange opening = layers.GetOpening(grids, upper, lower);
    const float depth = std::min(layers.GetDepth(grids, upper), opening.Ceiling - opening.Floor);
    const float flow = std::abs(pipe.Flow);
    const bool hasSpeed = depth >= MinWaterVelocityDepth;
    return Waterfall{
        core::ChunkToCell(space, grids.Depths.GetChunkCoord(upper.Chunk)) + core::IndexToLocal(space, upper.Column),
        core::FaceStep{ pipe.Axis, isAlongAxis ? 1 : -1 },
        edgeHeight,
        depth,
        lowerLevel,
        flow,
        hasSpeed ? flow / (depth * static_cast<float>(space.CellSize)) : 0.0f,
    };
}
} // namespace

void ForEachWaterfallInChunk(
    const WaterGrids& grids, const LowerWaterLayers& layers, int32_t chunk, float minDrop, core::FunctionRef<void(const Waterfall&)> fn)
{
    const auto visitPipe = [&](const Pipe& pipe) {
        // Most sides have no flow, so they are left out before anything else is read
        if (pipe.Flow == 0.0f)
        {
            return;
        }
        if (const std::optional<Waterfall> waterfall = FindWaterfall(grids, layers, pipe, minDrop); waterfall.has_value())
        {
            fn(*waterfall);
        }
    };

    // --- Between two top layers, whose flows are in the grids ---
    layers.ForEachSide(grids, chunk, [&](const LayerId& from, const LayerId& to, int32_t axis) {
        constexpr float WholeWidth = 1.0f;
        visitPipe(Pipe{ from, to, axis, WholeWidth, GetGridFlow(grids, axis, chunk, from.Column) });
    });

    // --- From or into a lower layer ---
    for (const Pipe& pipe : layers.GetChunk(chunk).Pipes)
    {
        visitPipe(pipe);
    }
}
} // namespace fudo::water
