// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "fudo/core/base/CommandQueue.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/base/Profiler.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/water/Api.h"
#include "fudo/water/LowerWaterSurfaceColumn.h"
#include "fudo/water/WaterCommand.h"
#include "fudo/water/WaterDesc.h"
#include "fudo/water/WaterLayer.h"
#include "fudo/water/WaterSurface.h"
#include "fudo/water/WaterVelocity.h"
#include "fudo/water/Waterfall.h"

namespace fudo::water
{
class LowerWater;
class LowerWaterSurfaces;
class TopWater;
class WaterRest;
struct ColumnWater;
struct LayerId;
struct WaterGrids;

/**
 * @class Water
 * @brief The water on the ground and in the spaces under it (e.g. under bridges, in tunnels): how deep it is in each column, and how it flows.
 *
 * It uses the virtual pipe method: neighboring columns are joined by a pipe, and the difference of their water levels speeds up the flow in it.
 * The flow is kept for the next step, so the water has momentum.
 *
 * - Water exists only in the chunks made with CreateChunk. Nothing flows out of them, as if there were a wall around them.
 * - Each column has a layer of water on its ground height (the top layer), and one in each space under it that it is given.
 *   There is no water in the air (waterfalls).
 * - Water flows between the layers of neighboring columns that are open to each other at some height.
 *   A layer can be under pressure, so water rises on the other side of a tunnel that goes down and up again.
 * - The water does not know the terrain. Whoever owns both gives it the ground heights.
 * - Water is changed with Enqueue, and the next Step applies it: added once (AddWaterCommand),
 *   or at every step by sources and drains placed until they are removed (e.g. a spring, and the foot of a river).
 *
 * Usage:
 * @code
 * Result<Water> water = Water::Create(desc, 9.81);
 * if (water.HasError()) { ... }
 *
 * const std::vector<float> ground(GetCellsPerChunk(desc.Space), 0.0f);
 * water->CreateChunk(ColumnChunkCoord{ 0, 0 }, ground);
 *
 * water->Enqueue(AddWaterCommand{ pos, 2.0f });
 * water->Enqueue(SetWaterSourceCommand{ 1, sourceMin, sourceMax, 0.5f });   // 0.5 m^3/s until it is removed
 * water->Step();
 * const float depth = water->GetDepth(column);
 * @endcode
 *
 * @note The depths are float, so the total amount of water drifts by rounding errors (but by nothing else) as the water moves.
 */
class Water
{
  private:
    /**
     * @struct PlacedSource
     * @brief A source placed with SetWaterSourceCommand.
     */
    struct PlacedSource
    {
        /** Never empty, and every column is in a chunk. */
        core::ColumnBox Columns;
        /** The height that chooses the layer in each column (m). */
        double Height;
        /** The depth added to each column at each step (m). */
        float StepDepth;
    };

    /**
     * @struct PlacedDrain
     * @brief A drain placed with SetWaterDrainCommand.
     */
    struct PlacedDrain
    {
        /** Never empty, and every column is in a chunk. */
        core::ColumnBox Columns;
        /** The heights that choose the lowest and the highest layer to drain in each column (m). */
        double Bottom;
        double Top;
    };

  public:
    /** Fails if desc and gravity fail Validate. */
    [[nodiscard]] static core::Result<Water> Create(const WaterDesc& desc, double gravity);

  public:
    // Move-only like the grids, with noexcept moves so the water can be stored in a Result
    Water(const Water&) = delete;
    FUDO_WATER_API Water(Water&&) noexcept;
    FUDO_WATER_API ~Water();

  private:
    Water(const WaterDesc& desc, double gravity);

  public:
    Water& operator=(const Water&) = delete;
    FUDO_WATER_API Water& operator=(Water&&) noexcept;

  public:
    [[nodiscard]] const core::ColumnSpace& GetSpace() const { return Desc.Space; }

    // --- The ground ---
    /**
     * Adds a chunk without water. From the next Step, water flows between it and the chunks next to it.
     *
     * Fails with ErrorCode::AlreadyExists if the chunk exists, or ErrorCode::InvalidArgument for wrong heights or layers.
     *
     * @param groundHeights The height of the ground in each column (m), in the order of LocalToIndex. They are copied.
     *                      There must be GetCellsPerChunk(GetSpace()) of them, each within MaxWaterGroundHeight.
     * @param lowerLayers   The spaces for water under the ground heights, in the order of their columns,
     *                      and from the highest to the lowest in a column. They are copied. Each must be within MaxWaterGroundHeight,
     *                      and under the ground height and the floor of the layer over it.
     */
    [[nodiscard]] core::ValidationResult CreateChunk(
        const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights, std::span<const LowerWaterLayer> lowerLayers = {});

    /**
     * Changes the ground and the lower layers of a chunk, e.g. after digging.
     * The arguments are the same as for CreateChunk, so without lowerLayers the chunk has only the top layer afterward.
     *
     * No water is lost. Each new layer takes the water of the old layers of its column that were open at some of its heights:
     * - Where there is one layer before and after, it keeps its depth, so the water level moves with the ground.
     * - Layers that become one (e.g. a bridge is removed) add their water up.
     * - Where a layer is divided (e.g. a bridge is placed in the water), the lowest part is filled up to its ceiling first, and the rest goes above.
     * - The water of a layer that is filled in is pushed out into the layers that it was joined to,
     *   also through others that are filled in with it. If there are none, it goes to the layer above.
     *
     * The flows go on where the layers of two columns are still open to each other at some of the same heights.
     *
     * If the ground and the layers are the same as before, nothing changes, also not the revisions.
     *
     * Fails with ErrorCode::OutOfRange if the chunk does not exist, or ErrorCode::InvalidArgument for wrong heights or layers.
     *
     * @note Water under pressure is deeper than its layer (see WaterLayer::Depth).
     *       If the ceiling over it is removed, all of that depth becomes open water, so the surface rises there for a moment and then spreads.
     */
    [[nodiscard]] core::ValidationResult SetGroundHeights(
        const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights, std::span<const LowerWaterLayer> lowerLayers = {});

    // --- Changing the water ---
    /**
     * Queues a command. It changes nothing until the next Step.
     *
     * Fails (and queues nothing):
     * - AddWaterCommand: with ErrorCode::OutOfRange if the position is not in a chunk of the water,
     *   or ErrorCode::InvalidArgument if the volume is not more than 0 or is deeper than MaxAddedWaterDepth on the column.
     * - SetWaterSourceCommand and SetWaterDrainCommand: with ErrorCode::OutOfRange if a column of the box is in no chunk of the water,
     *   or ErrorCode::InvalidArgument if the box has no column center inside or its bottom is above its top,
     *   or for a source if the volume per second is not more than 0 or one step of it is deeper than MaxAddedWaterDepth on its columns.
     * - The commands that remove never fail.
     */
    [[nodiscard]] core::ValidationResult Enqueue(const WaterCommand& command);

    /**
     * Applies the queued commands, then the sources and the drains (in this order, so a drain wins where it overlaps a source),
     * then advances the water by StepSeconds.
     */
    void Step();

    /** Tells profiler where the time of each Step goes, from the next Step. Nothing is told by default. */
    void SetProfiler(const core::Profiler& profiler) { Profiler = profiler; }

    // --- Reading at a position ---
    // The height of the position chooses the layer (see FindLayer)

    /**
     * The water in the layer that a position belongs to: the lowest layer of its column whose ceiling is above it.
     * So a position on a bridge gives the water there, and one under it the water under it.
     * A position in the ground belongs to the layer above it. Where a column has only the top layer, the height changes nothing.
     * std::nullopt outside the chunks of the water, for any position (including NaN).
     */
    [[nodiscard]] FUDO_WATER_API std::optional<WaterLayer> FindLayer(const core::WorldPos& pos) const;

    /**
     * Whether a position is in the water of its layer (see FindLayer): at or above the floor and below the water level.
     * False outside the chunks of the water, for any position (including NaN).
     */
    [[nodiscard]] FUDO_WATER_API bool IsUnderwater(const core::WorldPos& pos) const;

    /**
     * The water at a position in its layer (see FindLayer), blended from the columns around it,
     * so it changes smoothly as the position moves (e.g. for things that float on the water).
     * - Near the shore, the level is that of the wet columns most of the way to the center of a dry column (e.g. a cliff next to the water).
     *   At its center, it is the height of its ground.
     * - Only layers that are open to the layer of the position are blended, so the water under a bridge does not mix with the water on it.
     *   A column without such a layer (e.g. the wall of a tunnel) counts as dry.
     *
     * std::nullopt outside the chunks of the water, for any position (including NaN).
     *
     * @note It can still jump between two columns if a third one has water that is open to only one of them
     *       (e.g. water on the hill right next to the entrance of a tunnel), or near a ceiling that changes its height there.
     */
    [[nodiscard]] FUDO_WATER_API std::optional<WaterSurface> FindSurface(const core::WorldPos& pos) const;

    // --- Reading a column ---
    /** Calls fn for every layer of water in a column, also dry ones, from the top layer to the lowest. Nothing if its chunk does not exist. */
    FUDO_WATER_API void ForEachLayer(const core::ColumnCoord& column, core::FunctionRef<void(const WaterLayer&)> fn) const;

    /** The depth of the top layer of a column (m). 0 if its chunk does not exist. */
    [[nodiscard]] FUDO_WATER_API float GetDepth(const core::ColumnCoord& column) const;

    /** The height of the ground in a column (m), or nullptr if its chunk does not exist. */
    [[nodiscard]] FUDO_WATER_API const float* TryGetGroundHeight(const core::ColumnCoord& column) const;

    // --- Reading a chunk ---
    // For i in [0, GetChunkCount()), e.g. to read all of the water. The i-th view of the depths and of the ground heights are of the same chunk

    [[nodiscard]] FUDO_WATER_API int32_t GetChunkCount() const;

    /**
     * The depths of the top layer in the i-th chunk (m).
     *
     * @warning Valid only until the water is changed (CreateChunk, SetGroundHeights, Step) or destroyed.
     */
    [[nodiscard]] FUDO_WATER_API core::ChunkView<float, core::ColumnSpace> GetDepthView(int32_t index) const;

    /**
     * The ground heights of the i-th chunk (m).
     *
     * @warning Valid only until the water is changed (CreateChunk, SetGroundHeights) or destroyed.
     */
    [[nodiscard]] FUDO_WATER_API core::ChunkView<float, core::ColumnSpace> GetGroundHeightView(int32_t index) const;

    /**
     * Writes the velocity of the top layer in each column of the i-th chunk, in the order of LocalToIndex, e.g. to draw how it flows.
     * It is the average of the flows on the two sides of the column along each axis, divided by the area of the water they pass through.
     * Columns shallower than MinWaterVelocityDepth have none.
     *
     * @param velocities Exactly GetCellsPerChunk(GetSpace()) of them. Another size is a bug (asserts), and nothing is written then.
     */
    FUDO_WATER_API void GetVelocities(int32_t index, std::span<WaterVelocity> velocities) const;

    /**
     * Calls fn for the water in every layer under the top one in the i-th chunk, also dry ones, e.g. to draw the water under bridges.
     * In the order of LocalToIndex, and from the highest to the lowest in a column. It costs almost nothing in a chunk without lower layers.
     */
    FUDO_WATER_API void ForEachLowerLayer(int32_t index, core::FunctionRef<void(const core::ColumnCoord&, const WaterLayer&)> fn) const;

    /**
     * Calls fn for each side of a column where water falls into the next column, e.g. to draw waterfalls:
     * the water flows over the edge, and the water below (or the ground, if it is dry) is at least minDrop under that edge (m).
     * A minDrop below 0 is the same as 0. Also for the water of the lower layers, e.g. where it comes out of a tunnel in a cliff.
     *
     * Each waterfall is given once: those of the i-th chunk are on the sides from its columns to the next ones along X and Y,
     * so the column that the water falls from can be in the next chunk. Without a Step since the ground changed, they can be out of date.
     *
     * @note Even the thinnest flow counts, e.g. down the steps of a steep slope. Leave out what is too little to see by Waterfall::Flow.
     */
    FUDO_WATER_API void ForEachWaterfall(int32_t index, float minDrop, core::FunctionRef<void(const Waterfall&)> fn) const;

    // --- Drawing the surfaces under the top layer ---
    /**
     * Calls fn for each surface of the water under the top layer in the i-th chunk, to draw it, e.g. under bridges and in caves.
     * A surface is made of the layers that water can pass between, one for each column.
     * Where a passage goes over itself, or passages are not joined in the chunk or near it, there are several.
     * In front of an entrance, it also has the first LowerWaterSurfaceOpenColumns columns of the open water,
     * so a chunk without lower layers next to one with them can have surfaces too.
     * A surface with no water in or right next to it is left out. A chunk far from lower layers costs almost nothing.
     *
     * fn gets the columns of the chunk and LowerWaterSurfaceBorder columns around it, along X first, then Y:
     * GetLowerWaterSurfaceSize(GetSpace()) on each side. The border has the water that the surface goes on in, also where that is the top layer,
     * so the surfaces of neighboring chunks meet at the same levels.
     *
     * @warning The columns are valid only during the call.
     * @warning It can keep what it finds about the ground of the chunk for the next call, also in a const Water.
     *          Several threads can call this and GetLowerSurfaceHeights for different chunks at once, but not for the same chunk.
     */
    FUDO_WATER_API void ForEachLowerSurface(int32_t index, core::FunctionRef<void(std::span<const LowerWaterSurfaceColumn>)> fn) const;

    /**
     * Writes the heights in each column of the i-th chunk where the surfaces of ForEachLowerSurface are drawn,
     * so what draws the top layer can leave the water out there. In the order of LocalToIndex.
     * They only change with the ground (see GetGroundRevision), whether there is water or not.
     *
     * @param heights Exactly GetCellsPerChunk(GetSpace()) of them. Another size is a bug (asserts), and nothing is written then.
     * @return Whether there are any such heights in the chunk.
     * @warning The same as for ForEachLowerSurface: not from several threads at once for the same chunk.
     */
    FUDO_WATER_API bool GetLowerSurfaceHeights(int32_t index, std::span<HeightRange> heights) const;

    // --- What has changed ---
    /** Goes up each time a chunk gets other ground or layers (CreateChunk, SetGroundHeights). Never goes down. */
    [[nodiscard]] uint64_t GetGroundRevision() const { return GroundRevision; }

    /** Goes up at each Step, and each time GetGroundRevision does. Never goes down. */
    [[nodiscard]] uint64_t GetRevision() const { return Revision; }

    /**
     * The value of GetRevision when something in the i-th chunk last changed: its ground, or the depth or the velocity in any of its layers.
     * So a reader (e.g. what draws the water) keeps the GetRevision of its last read, and reads only the chunks with a higher one.
     *
     * @note It also goes up where the water only could have changed: in and next to every chunk with water, unless it rests (see WaterDesc::RestFlow).
     */
    [[nodiscard]] uint64_t GetChunkRevision(int32_t index) const { return ChunkRevisions[static_cast<std::size_t>(index)]; }

    /**
     * Like GetChunkRevision, for the surfaces that ForEachLowerSurface gives for the i-th chunk.
     * They also have the water of columns around the chunk, so it goes up with the chunks of those too.
     */
    [[nodiscard]] FUDO_WATER_API uint64_t GetLowerSurfaceRevision(int32_t index) const;

  private:
    // The checks of Enqueue for each command
    [[nodiscard]] core::ValidationResult ValidateCommand(const AddWaterCommand& command) const;
    [[nodiscard]] core::ValidationResult ValidateCommand(const SetWaterSourceCommand& command) const;
    [[nodiscard]] core::ValidationResult ValidateCommand(const SetWaterDrainCommand& command) const;
    [[nodiscard]] core::ValidationResult ValidateCommand(const RemoveWaterSourceCommand&) const { return core::MakeSuccess(); }
    [[nodiscard]] core::ValidationResult ValidateCommand(const RemoveWaterDrainCommand&) const { return core::MakeSuccess(); }

    /** Finds the columns of the box of a source or a drain. Fails as Enqueue describes. */
    [[nodiscard]] core::Result<core::ColumnBox> FindPlacementColumns(const core::WorldPos& min, const core::WorldPos& max) const;

    /** Checks the ground of a chunk. Fails as CreateChunk describes for wrong heights or layers. */
    [[nodiscard]] core::ValidationResult ValidateGround(std::span<const float> groundHeights, std::span<const LowerWaterLayer> lowerLayers) const;

    /**
     * Updates everything that depends on the ground, after the i-th chunk was created or its ground was set.
     * The revisions of the chunks next to it too: water that is pushed out can go into them, and the layers of both can be joined in another way.
     */
    void MarkGroundChanged(int32_t index);

    /** The layer that a position belongs to, as FindLayer describes, or std::nullopt outside the chunks. */
    [[nodiscard]] std::optional<LayerId> FindLayerId(const core::WorldPos& pos) const;

    /**
     * The water of a column that is open to a layer at a height, for FindSurface. Dry if there is a wall instead.
     * std::nullopt if the column is in no chunk.
     */
    [[nodiscard]] std::optional<ColumnWater> FindColumnWaterOpenTo(const LayerId& from, const core::ColumnCoord& column, double height) const;

    [[nodiscard]] WaterLayer GetLayer(const LayerId& id) const;

    // const here too, unlike the objects that the pointers give in a const function
    [[nodiscard]] const WaterGrids& GetTopGrids() const;
    [[nodiscard]] const LowerWater& GetLower() const { return *Lower; }

    /** Lets the next steps calculate a chunk, also if its water rests. To be called when something other than the flows changes its water. */
    void WakeUp(int32_t index);

    // The first parts of a Step

    void ApplyCommands();
    void ApplySourcesAndDrains();

    /** Finds the chunks that this step can leave out because their water stands still. */
    void UpdateRest(float restFlow);

    /** The last part of a Step: updates the revisions of the chunks that it calculated. */
    void UpdateChunkRevisions();

  private:
    WaterDesc Desc;

    core::Profiler Profiler;

    /** m/s^2. */
    double Gravity = 0.0;

    uint64_t GroundRevision = 0;
    uint64_t Revision = 0;

    /** See GetChunkRevision. One for each chunk. */
    std::vector<uint64_t> ChunkRevisions;

    core::CommandQueue<WaterCommand> Commands;

    /** Ordered, so they are applied in the same order whatever order they were placed in. */
    std::map<uint32_t, PlacedSource> SourcesById;

    /** Ordered for the same reason. */
    std::map<uint32_t, PlacedDrain> DrainsById;

    // Pointers, so that how the layers are kept stays out of this header. Never null, except in a moved-from object.

    std::unique_ptr<TopWater> Top;
    std::unique_ptr<LowerWater> Lower;
    std::unique_ptr<WaterRest> Rest;
    /** It reads Top and Lower, which stay at the same place when the water is moved. */
    std::unique_ptr<LowerWaterSurfaces> LowerSurfaces;
};
} // namespace fudo::water
