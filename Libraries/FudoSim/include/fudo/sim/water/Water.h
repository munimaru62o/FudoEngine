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
#include "fudo/sim/Api.h"
#include "fudo/sim/water/LowerWaterSurface.h"
#include "fudo/sim/water/WaterCommand.h"
#include "fudo/sim/water/WaterLayer.h"
#include "fudo/sim/water/WaterVelocity.h"

namespace fudo::sim
{
namespace water
{
class LowerWater;
class TopWater;
struct LayerId;
struct WaterGrids;
} // namespace water

// The limits of the input. They are far beyond any real use, and far below the largest float,
// so nothing overflows in the calculation, not even in a difference or a product of the values.

/** The ground heights are from -MaxGroundHeight to MaxGroundHeight (m). */
inline constexpr float MaxGroundHeight = 1.0e6f;

/** The most water that one AddWaterCommand, or a source in one step, can add, as a depth on a column (m). */
inline constexpr float MaxAddedDepth = 1.0e6f;

/**
 * Columns shallower than this have no velocity (m).
 * The flows through a nearly dry column, divided by its tiny depth, would give speeds that mean nothing.
 */
inline constexpr float MinVelocityDepth = 0.001f;

/**
 * A column this deep or deeper counts fully as wet near the shore (m).
 * Shallower columns count less, down to not at all when dry, so the shore does not jump when a column becomes wet or dry.
 * Used for the level of Water::FindSurface, and meant for drawing the shore too (e.g. given to materials),
 * so both count a column as wet from the same depth. How they find the level near the shore can still differ.
 */
inline constexpr float FullyWetDepth = 0.005f;

/**
 * @struct WaterSurface
 * @brief The water at a position, from Water::FindSurface.
 */
struct WaterSurface
{
    /**
     * The height of the water surface (m). Over dry ground near wet columns, the level of those columns.
     * Toward the center of a dry column, it goes to the height of its ground (see Water::FindSurface).
     * Above the ceiling where the water is under pressure (see WaterLayer::Depth).
     */
    float Level = 0.0f;

    /** m. */
    float Depth = 0.0f;

    WaterVelocity Velocity;
};

/**
 * @struct WaterDesc
 * @brief The settings of the water.
 *
 * The values come from external data (UE settings, test code, ...).
 *
 * @note The defaults are intentionally invalid, so a WaterDesc whose values were never set fails Validate().
 */
struct WaterDesc
{
    core::ColumnSpace Space;

    /** The time that one Step advances (s). More than 0. */
    double StepSeconds = 0.0;

    /**
     * The depth of the pipes that join neighboring columns (m). More than 0.
     * Waves travel at sqrt(gravity * PipeDepth) m/s (gravity is the acceleration of gravity), whatever the real depth of the water is,
     * so use the typical depth of the water in the game. Larger values need a shorter step (see Validate).
     */
    double PipeDepth = 0.0;

    /**
     * How fast flows lose their speed (1/s). 0 or more.
     * A flow that nothing drives falls to exp(-FlowDamping) of its speed in one second.
     *
     * @note It slows deep and shallow water alike, so on a slope it limits how much water can flow down
     *       to gravity * PipeDepth * slope / FlowDamping (m^3/s for each meter of width). More than that piles up.
     *       With 0 and no BottomFriction, waves never settle.
     */
    double FlowDamping = 0.0;

    /**
     * How strongly the ground slows the water that flows over it (a drag coefficient, without a unit). 0 or more.
     * It slows shallow water far more than deep water, so a river on a slope gets a depth instead of running thin and fast:
     * with a flow of q m^3/s for each meter of its width and little FlowDamping,
     * about (BottomFriction * q^2 / (gravity * slope))^(1/3) m, whatever the PipeDepth is.
     * About 0.013 is typical for a river, and larger values make it deeper and slower. With 0 there is no friction.
     */
    double BottomFriction = 0.0;
};

/**
 * Fails with ErrorCode::InvalidArgument if a value breaks its rule, if gravity is not more than 0,
 * if StepSeconds is too long for the other values,
 * or if the values are so large or small that the calculation could overflow.
 *
 * With too long a step the water overshoots the level it moves toward, by more at each step, and never calms down.
 * The limit depends only on the settings and not on the state of the water, so water that passes here stays stable.
 * It is at most about 0.7 * CellSize / sqrt(gravity * PipeDepth) seconds, and shorter with strong damping.
 * With the gravity of the Earth, that is 0.22 s for a CellSize and a PipeDepth of 1 m.
 *
 * @param gravity The acceleration of gravity (m/s^2), pulling down along -Z.
 *                Not in WaterDesc, since a world has one gravity for everything that uses it (see world::WorldDesc::Gravity).
 */
[[nodiscard]] FUDO_SIM_API core::ValidationResult Validate(const WaterDesc& desc, double gravity);

/**
 * @class Water
 * @brief The water on the ground and in the spaces under it (e.g. under bridges, in tunnels): how deep it is in each column, and how it flows.
 *
 * It uses the virtual pipe method. Neighboring columns are joined by a pipe,
 * the difference of their water levels speeds up the flow in the pipe, and the flow is kept for the next step,
 * so the water has momentum.
 *
 * - Water exists only in the chunks made with CreateChunk. Nothing flows out of them, as if there were a wall around them.
 * - Each column has a ground height with water on it (the top layer),
 *   and a layer of water for each space under it that it is given (e.g. under a bridge, in a tunnel). There is no water in the air (waterfalls).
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
    FUDO_SIM_API Water(Water&&) noexcept;
    FUDO_SIM_API ~Water();

  private:
    Water(const WaterDesc& desc, double gravity);

  public:
    Water& operator=(const Water&) = delete;
    FUDO_SIM_API Water& operator=(Water&&) noexcept;

  public:
    [[nodiscard]] const core::ColumnSpace& GetSpace() const { return Desc.Space; }

    // --- The ground ---

    /**
     * Adds a chunk without water. From the next Step, water flows between it and the chunks next to it.
     *
     * Fails with ErrorCode::AlreadyExists if the chunk exists, or ErrorCode::InvalidArgument for wrong heights or layers.
     *
     * @param groundHeights The height of the ground in each column (m), in the order of LocalToIndex. They are copied.
     *                      There must be GetCellsPerChunk(GetSpace()) of them, each within MaxGroundHeight.
     * @param lowerLayers   The spaces for water under the ground heights, in the order of their columns,
     *                      and from the highest to the lowest in a column. They are copied. Each must be within MaxGroundHeight,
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
     *   or ErrorCode::InvalidArgument if the volume is not more than 0 or is deeper than MaxAddedDepth on the column.
     * - SetWaterSourceCommand and SetWaterDrainCommand: with ErrorCode::OutOfRange if a column of the box is in no chunk of the water,
     *   or ErrorCode::InvalidArgument if the box has no column center inside or its bottom is above its top,
     *   or for a source if the volume per second is not more than 0 or one step of it is deeper than MaxAddedDepth on its columns.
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

    // --- Reading ---

    // By a position: its height chooses the layer (see FindLayer)

    /**
     * The water in the layer that a position belongs to: the lowest layer of its column whose ceiling is above it.
     * So a position on a bridge gives the water there, and one under it the water under it.
     * A position in the ground belongs to the layer above it. Where a column has only the top layer, the height changes nothing.
     * std::nullopt outside the chunks of the water, for any position (including NaN).
     */
    [[nodiscard]] FUDO_SIM_API std::optional<WaterLayer> FindLayer(const core::WorldPos& pos) const;

    /**
     * Whether a position is in the water of its layer (see FindLayer): at or above the floor and below the water level.
     * False outside the chunks of the water, for any position (including NaN).
     */
    [[nodiscard]] FUDO_SIM_API bool IsUnderwater(const core::WorldPos& pos) const;

    /**
     * The water at a position in its layer (see FindLayer), blended from the columns around it,
     * so it changes smoothly as the position moves from column to column (e.g. for things that float on the water).
     * Near the shore, the level is the level of the wet columns most of the way to the center of a dry column next to them,
     * instead of rising toward its ground (e.g. a cliff next to the water), and is the height of its ground at its center.
     * Only the water in layers that are open to the layer of the position is blended,
     * so it goes on smoothly from a river to under a bridge, and does not mix with the water on the bridge.
     * A column without such a layer (e.g. the wall of a tunnel) counts as dry.
     * std::nullopt outside the chunks of the water, for any position (including NaN).
     *
     * @note It can still jump between two columns if a third one has water that is open to only one of them
     *       (e.g. water on the hill right next to the entrance of a tunnel), or near a ceiling that changes its height there.
     */
    [[nodiscard]] FUDO_SIM_API std::optional<WaterSurface> FindSurface(const core::WorldPos& pos) const;

    // By a column or a chunk. Except for ForEachLayer, ForEachLowerLayer and the functions for lower surfaces, only the top layer is read

    /** Calls fn for every layer of water in a column, also dry ones, from the top layer to the lowest. Nothing if its chunk does not exist. */
    FUDO_SIM_API void ForEachLayer(const core::ColumnCoord& column, core::FunctionRef<void(const WaterLayer&)> fn) const;

    /** The depth of the top layer of a column (m). 0 if its chunk does not exist. */
    [[nodiscard]] FUDO_SIM_API float GetDepth(const core::ColumnCoord& column) const;

    /** The height of the ground in a column (m), or nullptr if its chunk does not exist. */
    [[nodiscard]] FUDO_SIM_API const float* TryGetGroundHeight(const core::ColumnCoord& column) const;

    // Every chunk at once, for i in [0, GetChunkCount()), e.g. to draw the water.
    // The i-th view of the depths and of the ground heights are of the same chunk.

    [[nodiscard]] FUDO_SIM_API int32_t GetChunkCount() const;

    /**
     * The depths of the i-th chunk (m).
     *
     * @warning Valid only until the water is changed (CreateChunk, SetGroundHeights, Step) or destroyed.
     */
    [[nodiscard]] FUDO_SIM_API core::ChunkView<float, core::ColumnSpace> GetDepthView(int32_t index) const;

    /**
     * The ground heights of the i-th chunk (m).
     *
     * @warning Valid only until the water is changed (CreateChunk, SetGroundHeights) or destroyed.
     */
    [[nodiscard]] FUDO_SIM_API core::ChunkView<float, core::ColumnSpace> GetGroundHeightView(int32_t index) const;

    /**
     * Writes the velocity of the water in each column of the i-th chunk, in the order of LocalToIndex, e.g. to draw how it flows.
     * It is the average of the flows on the two sides of the column along each axis, divided by the area of the water they pass through.
     * Columns shallower than MinVelocityDepth have none.
     *
     * @param velocities Exactly GetCellsPerChunk(GetSpace()) of them. Another size is a bug (asserts), and nothing is written then.
     */
    FUDO_SIM_API void GetVelocities(int32_t index, std::span<WaterVelocity> velocities) const;

    /**
     * Calls fn for the water in every layer under the top one in the i-th chunk, also dry ones, e.g. to draw the water under bridges.
     * In the order of LocalToIndex, and from the highest to the lowest in a column.
     * It does not visit the columns without lower layers, so it costs almost nothing in a chunk that has none.
     */
    FUDO_SIM_API void ForEachLowerLayer(int32_t index, core::FunctionRef<void(const core::ColumnCoord&, const WaterLayer&)> fn) const;

    /**
     * Calls fn for each surface of the water under the top layer in the i-th chunk, to draw it, e.g. under bridges and in caves.
     * A surface is made of the layers that water can pass between, one for each column.
     * Where a passage goes over itself, or passages are not joined in the chunk or near it, there are several.
     * Next to an entrance, it also has the first LowerSurfaceOpenColumns columns of the open water,
     * so that is the case for a chunk next to one with lower layers too.
     * A surface with no water in or right next to it is left out. A chunk far from lower layers costs almost nothing.
     *
     * fn gets the columns of the chunk and LowerSurfaceBorder columns around it, along X first, then Y:
     * GetLowerSurfaceSize(GetSpace()) on each side. The border has the values of the water that the surface goes on in,
     * also where that is the top layer, so the surfaces of the chunks next to each other meet at the same levels.
     *
     * @warning The columns are valid only during the call.
     */
    FUDO_SIM_API void ForEachLowerSurface(int32_t index, core::FunctionRef<void(std::span<const LowerSurfaceColumn>)> fn) const;

    /**
     * Writes the heights in each column of the i-th chunk where the surfaces of ForEachLowerSurface are drawn,
     * so what draws the top layer can leave the water out there. In the order of LocalToIndex.
     * They only change with the ground (see GetGroundRevision), whether there is water or not.
     *
     * @param heights Exactly GetCellsPerChunk(GetSpace()) of them. Another size is a bug (asserts), and nothing is written then.
     * @return Whether there are any such heights in the chunk.
     */
    FUDO_SIM_API bool GetLowerSurfaceHeights(int32_t index, std::span<SurfaceHeights> heights) const;

    /** Goes up each time the ground or the layers of a chunk are set (CreateChunk, SetGroundHeights). Never goes down. */
    [[nodiscard]] uint64_t GetGroundRevision() const { return GroundRevision; }

    /** Goes up at each Step, and each time the ground of a chunk is set. Never goes down. */
    [[nodiscard]] uint64_t GetRevision() const { return Revision; }

    /**
     * The value of GetRevision when something in the i-th chunk last changed: its ground, or the depth or the velocity in any of its layers.
     * So a reader keeps the value of GetRevision from when it last read the water, and reads only the chunks with a higher one, e.g. to draw it.
     *
     * @note It also goes up where the water only could have changed: in and next to every chunk with water, even if the water is still.
     */
    [[nodiscard]] uint64_t GetChunkRevision(int32_t index) const { return ChunkRevisions[static_cast<std::size_t>(index)]; }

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

    /** The velocity of the water in a column, as GetVelocities gives it. The column's chunk must exist. */
    [[nodiscard]] WaterVelocity GetColumnVelocity(const core::ColumnCoord& column) const;

    /** The layer that a position belongs to, as FindLayer describes, or std::nullopt outside the chunks. */
    [[nodiscard]] std::optional<water::LayerId> FindLayerId(const core::WorldPos& pos) const;

    [[nodiscard]] WaterLayer GetLayer(const water::LayerId& id) const;

    // const here too, unlike the objects that the pointers give in a const function
    [[nodiscard]] const water::WaterGrids& GetTopGrids() const;
    [[nodiscard]] const water::LowerWater& GetLower() const { return *Lower; }

    // The first parts of a Step

    void ApplyCommands();
    void ApplySourcesAndDrains();

    /** The last part of a Step: updates the revisions of the chunks that it calculated. */
    void UpdateChunkRevisions();

  private:
    WaterDesc Desc;

    /** Set by SetProfiler. */
    core::Profiler Profiler;

    /** The acceleration of gravity (m/s^2) given to Create. */
    double Gravity = 0.0;

    /** See GetGroundRevision. */
    uint64_t GroundRevision = 0;

    /** See GetRevision. */
    uint64_t Revision = 0;

    /** See GetChunkRevision. One for each chunk. */
    std::vector<uint64_t> ChunkRevisions;

    core::CommandQueue<WaterCommand> Commands;

    /** By their Ids. Ordered, so they are applied in the same order whatever order they were placed in. */
    std::map<uint32_t, PlacedSource> SourcesById;

    /** By their Ids, ordered as well. */
    std::map<uint32_t, PlacedDrain> DrainsById;

    // Pointers, so that how the layers are kept stays out of this header. Never null, except in a moved-from object.

    std::unique_ptr<water::TopWater> Top;
    std::unique_ptr<water::LowerWater> Lower;
};
} // namespace fudo::sim
