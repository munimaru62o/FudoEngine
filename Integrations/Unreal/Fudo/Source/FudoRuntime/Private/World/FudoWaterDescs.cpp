// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "World/FudoWaterDescs.h"

#include "Areas/FudoWaterArea.h"
#include "Engine/World.h"
#include "FudoConversion.h"
#include "FudoLog.h"
#include "Settings/FudoSettings.h"
#include "World/FudoLevelActors.h"

#include "fudo/core/base/Result.h"
#include "fudo/core/space/ColumnSpace.h"

namespace
{
/**
 * The most columns the area of the water may have (2^22, or 1 km x 1 km with columns of 0.5 m).
 * Every column takes up memory, and is calculated at each step while there is water around, so a box scaled by mistake could stall the game.
 */
constexpr int64 MaxWaterColumns = int64{ 1 } << 22;

/**
 * The chunks and the floor of the water area placed in a level. Logs why and returns false if the area cannot be used.
 *
 * @param waterSpace Must have passed fudo::core::Validate().
 */
bool ConvertWaterArea(const AFudoWaterArea& area, const fudo::core::ColumnSpace& waterSpace, fudo::world::WaterAreaDesc& out)
{
    const FBox box = area.GetBox();
    const fudo::core::Result<fudo::core::ColumnChunkBox> chunks =
        fudo::core::WorldBoxToChunks(waterSpace, FudoConversion::ToFudo(box.Min), FudoConversion::ToFudo(box.Max));
    if (chunks.HasError())
    {
        LogFudoError(*area.GetName(), chunks.GetError());
        return false;
    }

    const int64 chunkCountX = int64{ chunks->Max.X } - chunks->Min.X + 1;
    const int64 chunkCountY = int64{ chunks->Max.Y } - chunks->Min.Y + 1;
    const int64 maxChunkCount = MaxWaterColumns / fudo::core::GetCellsPerChunk(waterSpace);
    // Divided instead of multiplied, so a huge area does not overflow
    if (chunkCountX > maxChunkCount / chunkCountY)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("%s: the area of %lld x %lld water chunks has more than %lld columns, so the level has no water"),
            *area.GetName(),
            chunkCountX,
            chunkCountY,
            MaxWaterColumns);
        return false;
    }
    out.MinChunk = chunks->Min;
    out.MaxChunk = chunks->Max;
    out.FloorHeight = static_cast<float>(FudoConversion::ToFudoLength(box.Min.Z));
    return true;
}
} // namespace

TOptional<FWaterDescs> MakeWaterDescs(const UFudoSettings& settings, UWorld& level, double gravity)
{
    const AFudoWaterArea* area = FindOnlyActor<AFudoWaterArea>(level);
    if (area == nullptr)
    {
        return {};
    }

    // Checked here for a clearer message than the one of the water settings below
    if (gravity <= 0.0)
    {
        UE_LOG(LogFudo,
            Error,
            TEXT("The gravity of the level (%f cm/s^2 along Z, from World Settings or Project Settings > Physics) has to pull down for the water to "
                 "flow, so the level has no water"),
            level.GetGravityZ());
        return {};
    }

    FWaterDescs descs;
    descs.Water.Space.CellSize = settings.WaterCellSize;
    descs.Water.Space.ChunkShift = settings.WaterChunkShift;
    descs.Water.StepSeconds = 1.0 / settings.StepsPerSecond;
    descs.Water.PipeDepth = settings.WaterPipeDepth;
    descs.Water.FlowDamping = settings.WaterFlowDamping;
    descs.Water.BottomFriction = settings.WaterBottomFriction;
    descs.Water.RestFlow = settings.WaterRestFlow;
    // World::Create checks this too, but the area can only be converted with a valid size of the columns
    if (const fudo::core::ValidationResult valid = fudo::water::Validate(descs.Water, gravity); valid.HasError())
    {
        LogFudoError(TEXT("The water settings in Project Settings > Plugins > Fudo are not valid, so the level has no water"), valid.GetError());
        return {};
    }
    if (!ConvertWaterArea(*area, descs.Water.Space, descs.Area))
    {
        return {};
    }
    return descs;
}
