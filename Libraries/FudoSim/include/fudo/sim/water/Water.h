// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>

#include "fudo/core/base/CommandQueue.h"
#include "fudo/core/base/Profiler.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/sim/Api.h"
#include "fudo/sim/water/WaterCommand.h"

namespace fudo::sim
{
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

/** The tag of WaterVelocity. Never defined; only a name. */
struct WaterVelocityTag;

/** How fast the water in a column moves (m/s), along X and Y. */
using WaterVelocity = core::Vec2<WaterVelocityTag, float>;

/**
 * @struct WaterSurface
 * @brief The water at a position seen from above, from Water::FindSurface.
 */
struct WaterSurface
{
    /**
     * The height of the water surface (m). Over dry ground near wet columns, the level of those columns.
     * Toward the center of a dry column, it goes to the height of its ground (see Water::FindSurface).
     */
    float Level = 0.0f;

    /** m. */
    float Depth = 0.0f;

    WaterVelocity Velocity;
};

/**
 * @struct WaterDesc
 * @brief The settings of the surface water.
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
     * @note With 0, waves never settle.
     */
    double FlowDamping = 0.0;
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
 * @brief The water on the surface: how deep it is on each column of the ground, and how it flows.
 *
 * It uses the virtual pipe method. Neighboring columns are joined by a pipe,
 * the difference of their water levels speeds up the flow in the pipe, and the flow is kept for the next step,
 * so the water has momentum.
 *
 * - Water exists only in the chunks made with CreateChunk. Nothing flows out of them, as if there were a wall around them.
 * - Each column has one ground height and one body of water on it,
 *   so there is no water under a ceiling (tunnels, caves) and none in the air (waterfalls).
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
    using FloatGrid = core::DenseChunkedGrid<float, core::ColumnSpace>;

    /**
     * @struct PlacedSource
     * @brief A source placed with SetWaterSourceCommand.
     */
    struct PlacedSource
    {
        /** Never empty, and every column is in a chunk. */
        core::ColumnBox Columns;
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
    };

  public:
    /** Fails if desc and gravity fail Validate. */
    [[nodiscard]] static core::Result<Water> Create(const WaterDesc& desc, double gravity);

  public:
    // Move-only like the grids, with noexcept moves so the water can be stored in a Result
    Water(const Water&) = delete;
    Water(Water&&) noexcept = default;
    ~Water() = default;

  private:
    Water(const WaterDesc& desc, double gravity);

  public:
    Water& operator=(const Water&) = delete;
    Water& operator=(Water&&) noexcept = default;

  public:
    [[nodiscard]] const core::ColumnSpace& GetSpace() const { return Desc.Space; }

    // --- The ground ---

    /**
     * Adds a chunk without water. From the next Step, water flows between it and the chunks next to it.
     *
     * Fails with ErrorCode::AlreadyExists if the chunk exists, or ErrorCode::InvalidArgument for wrong heights.
     *
     * @param groundHeights The height of the ground in each column (m), in the order of LocalToIndex. They are copied.
     *                      There must be GetCellsPerChunk(GetSpace()) of them, each within MaxGroundHeight.
     */
    [[nodiscard]] core::ValidationResult CreateChunk(const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights);

    /**
     * Changes the ground of a chunk, e.g. after digging.
     * Each column keeps the depth of its water, so the water level moves with the ground.
     *
     * Fails with ErrorCode::OutOfRange if the chunk does not exist, or ErrorCode::InvalidArgument for wrong heights.
     * The heights are the same as for CreateChunk.
     */
    [[nodiscard]] core::ValidationResult SetGroundHeights(const core::ColumnChunkCoord& chunk, std::span<const float> groundHeights);

    // --- Changing the water ---

    /**
     * Queues a command. It changes nothing until the next Step.
     *
     * Fails (and queues nothing):
     * - AddWaterCommand: with ErrorCode::OutOfRange if the position is not in a chunk of the water,
     *   or ErrorCode::InvalidArgument if the volume is not more than 0 or is deeper than MaxAddedDepth on the column.
     * - SetWaterSourceCommand and SetWaterDrainCommand: with ErrorCode::OutOfRange if a column of the box is in no chunk of the water,
     *   or ErrorCode::InvalidArgument if the box has no column center inside,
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

    /** The depth of the water on a column (m). 0 if its chunk does not exist. */
    [[nodiscard]] FUDO_SIM_API float GetDepth(const core::ColumnCoord& column) const;

    /** The height of the ground in a column (m), or nullptr if its chunk does not exist. */
    [[nodiscard]] FUDO_SIM_API const float* TryGetGroundHeight(const core::ColumnCoord& column) const;

    /**
     * Whether a position is in the water: at or above the ground and below the water level.
     * False outside the chunks of the water, for any position (including NaN).
     */
    [[nodiscard]] FUDO_SIM_API bool IsUnderwater(const core::WorldPos& pos) const;

    /**
     * The water at a position seen from above (its Z is not used), blended from the columns around it,
     * so it changes smoothly as the position moves from column to column (e.g. for things that float on the water).
     * Near the shore, the level is the level of the wet columns most of the way to the center of a dry column next to them,
     * instead of rising toward its ground (e.g. a cliff next to the water), and is the height of its ground at its center.
     * std::nullopt outside the chunks of the water, for any position (including NaN).
     */
    [[nodiscard]] FUDO_SIM_API std::optional<WaterSurface> FindSurface(const core::WorldPos& pos) const;

    // Every chunk at once, for i in [0, GetChunkCount()), e.g. to draw the water.
    // The i-th view of the depths and of the ground heights are of the same chunk.

    [[nodiscard]] int32_t GetChunkCount() const { return Depths.GetChunkCount(); }

    /**
     * The depths of the i-th chunk (m).
     *
     * @warning Valid only until the water is changed (CreateChunk, Step) or destroyed.
     */
    [[nodiscard]] core::ChunkView<float, core::ColumnSpace> GetDepthView(int32_t index) const { return Depths.GetChunkView(index); }

    /**
     * The ground heights of the i-th chunk (m).
     *
     * @warning Valid only until the water is changed (CreateChunk, SetGroundHeights) or destroyed.
     */
    [[nodiscard]] core::ChunkView<float, core::ColumnSpace> GetGroundHeightView(int32_t index) const { return GroundHeights.GetChunkView(index); }

    /**
     * Writes the velocity of the water in each column of the i-th chunk, in the order of LocalToIndex, e.g. to draw how it flows.
     * It is the average of the flows on the two sides of the column along each axis, divided by the area of the water they pass through.
     * Columns shallower than MinVelocityDepth have none.
     *
     * @param velocities Exactly GetCellsPerChunk(GetSpace()) of them. Another size is a bug (asserts), and nothing is written then.
     */
    FUDO_SIM_API void GetVelocities(int32_t index, std::span<WaterVelocity> velocities) const;

  private:
    // The checks of Enqueue for each command
    [[nodiscard]] core::ValidationResult ValidateCommand(const AddWaterCommand& command) const;
    [[nodiscard]] core::ValidationResult ValidateCommand(const SetWaterSourceCommand& command) const;
    [[nodiscard]] core::ValidationResult ValidateCommand(const SetWaterDrainCommand& command) const;
    [[nodiscard]] static core::ValidationResult ValidateCommand(const RemoveWaterSourceCommand&) { return core::MakeSuccess(); }
    [[nodiscard]] static core::ValidationResult ValidateCommand(const RemoveWaterDrainCommand&) { return core::MakeSuccess(); }

    /**
     * The columns of the box of a source or a drain.
     * Fails with ErrorCode::OutOfRange if a column of it is in no chunk, or ErrorCode::InvalidArgument if it has no column.
     */
    [[nodiscard]] core::Result<core::ColumnBox> FindColumns(const core::WorldPos& min, const core::WorldPos& max) const;

    /** Fails unless there is one height within MaxGroundHeight for each column of a chunk. */
    [[nodiscard]] core::ValidationResult ValidateGroundHeights(std::span<const float> groundHeights) const;

    /** The velocity of the water in a column, as GetVelocities gives it. The column's chunk must exist. */
    [[nodiscard]] WaterVelocity GetColumnVelocity(const core::ColumnCoord& column) const;

    // The parts of a Step, in order. Each visits every column,
    // and reads only what the parts before it wrote, so the result does not depend on the order of the chunks.

    void ApplyCommands();
    void ApplySourcesAndDrains();
    void UpdateFlows();
    void UpdateOutflowScales();
    void LimitFlows();
    void MoveWater();

  private:
    WaterDesc Desc;

    /** Set by SetProfiler. */
    core::Profiler Profiler;

    /** The acceleration of gravity (m/s^2) given to Create. */
    double Gravity = 0.0;

    core::CommandQueue<WaterCommand> Commands;

    /** By their Ids. Ordered, so they are applied in the same order whatever order they were placed in. */
    std::map<uint32_t, PlacedSource> SourcesById;

    /** By their Ids, ordered as well. */
    std::map<uint32_t, PlacedDrain> DrainsById;

    // One value per column in each grid.
    // Every grid has the same chunks, created in the same order, so the i-th chunk is the same one in all of them.

    /** The height of the ground (m). */
    FloatGrid GroundHeights;

    /** The depth of the water (m). Never below 0. */
    FloatGrid Depths;

    /**
     * The flow from the column to the next one along +X (m^3/s). Negative if the water flows the other way.
     * The flow on the column's other side belongs to the column before it, so each side between two columns has one flow.
     */
    FloatGrid FlowsX;

    /** The same along +Y. */
    FloatGrid FlowsY;

    /** The part of the flows out of the column that its water is enough for (0 to 1). Only used during a Step. */
    FloatGrid OutflowScales;
};
} // namespace fudo::sim
