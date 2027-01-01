// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <span>

#include "fudo/core/base/CommandQueue.h"
#include "fudo/core/base/Profiler.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/CellBoxLayout.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/wind/Api.h"
#include "fudo/wind/WindCommand.h"
#include "fudo/wind/WindDesc.h"
#include "fudo/wind/WindObstacle.h"
#include "fudo/wind/WindVelocity.h"

namespace fudo::wind
{
class WindField;

/**
 * @class Wind
 * @brief The wind: how fast the air moves in each cell of a 3D grid.
 *
 * Each step, the wind carries itself along (semi-Lagrangian advection),
 * then the pressure pushes the air from where it piles up to where it thins out,
 * so as much air flows into each cell as out of it (projection, as in the stable fluids of Jos Stam).
 *
 * - The velocities are on the faces between the cells: the X velocity of a cell is on its face toward +X, and so on.
 * - Wind exists only in a box of cells (WindDesc::Cells), and every cell of it is calculated at each step.
 * - The cells with a missing neighbor on any side are the edge of the wind, and hold the ambient wind.
 *   Where it blows into the region, the faces from the edge into the region hold it too, so it pushes the air in.
 *   Where it blows out, the edge has no pressure, so the air flows out freely.
 *   Make the box a little larger than the place to watch: the wind right next to the edge is less real.
 * - Solid things (e.g. the terrain) can be in the way (SetObstacles): how much of each cell they fill, and how open each face is.
 *   The air flows through only that much of a face, and a face that is fully closed has no wind.
 *   A face at the edge of the wind with no cell before it is as open as the cell leaves it.
 * - The ambient wind is changed with Enqueue, and the next Step applies it.
 *   Forces (SetWindForceCommand) pull the wind in a box toward a velocity, from the next Step until they are removed.
 * - The readings (FindVelocity, GetVelocities) give the average velocity over each face: the velocity through its open part,
 *   times how open it is. So the wind weakens smoothly toward a face that is nearly closed, and is 0 on a face that is fully closed.
 *   They change only when GetRevision changes.
 *
 * Usage:
 * @code
 * Result<Wind> wind = Wind::Create(desc);
 * if (wind.HasError()) { ... }
 *
 * wind->SetObstacles(groundCells, groundObstacles);   // e.g. from the terrain
 * wind->Enqueue(SetAmbientWindCommand{ WindVelocity{ 5.0f, 0.0f, 0.0f } });
 * wind->Step();
 * const WindVelocity velocity = wind->FindVelocity(pos);
 * @endcode
 */
class Wind
{
  private:
    /**
     * @struct PlacedForce
     * @brief A force placed with SetWindForceCommand.
     */
    struct PlacedForce
    {
        /** Never empty, and every cell is in the box of the wind. */
        core::CellBox Cells;
        WindVelocity Wind;
        /** See SetWindForceCommand::Rate (1/s). */
        float Rate;
    };

  public:
    /** Fails if desc fails Validate. */
    [[nodiscard]] static core::Result<Wind> Create(const WindDesc& desc);

  public:
    // Move-only like the grids, with noexcept moves so the wind can be stored in a Result
    Wind(const Wind&) = delete;
    FUDO_WIND_API Wind(Wind&&) noexcept;
    FUDO_WIND_API ~Wind();

  private:
    explicit Wind(const WindDesc& desc);

  public:
    Wind& operator=(const Wind&) = delete;
    FUDO_WIND_API Wind& operator=(Wind&&) noexcept;

  public:
    /** The space of the cells, for the conversions between positions and cells. The wind has no chunks, so its ChunkShift is 0. */
    [[nodiscard]] FUDO_WIND_API core::GridSpace GetSpace() const;

    /** The cells where the wind is calculated (WindDesc::Cells), and their order in the array of GetVelocities. */
    [[nodiscard]] FUDO_WIND_API core::CellBoxLayout GetLayout() const;

    /**
     * Sets how much solid things (e.g. the terrain) are in the way in each cell of a box, and on its faces toward +X, +Y and +Z.
     * It counts from the next Step. Every cell is open until then.
     *
     * Fails (and sets nothing) with ErrorCode::InvalidArgument if the box is empty,
     * if obstacles does not have one for each cell of the box, or if a share in them is not from 0 to 1 (including NaN),
     * or with ErrorCode::OutOfRange if a cell of the box is outside the cells of the wind.
     *
     * @param obstacles The obstacles of the cells of the box, along X first, then Y, then Z.
     * @note The faces toward -X, -Y and -Z of the box belong to the cells before it, and are not changed.
     * @note A face less open than MinWindOpenShare is kept closed (0), e.g. a gap of a few terrain cells in a large wall.
     */
    [[nodiscard]] core::ValidationResult SetObstacles(const core::CellBox& cells, std::span<const WindObstacle> obstacles);

    // --- Changing the wind ---

    /**
     * Queues a command. It changes nothing until the next Step.
     *
     * Fails (and queues nothing):
     * - SetAmbientWindCommand and SetWindForceCommand: with ErrorCode::InvalidArgument if a component of the wind is not within MaxWindSpeed
     *   (including NaN).
     * - SetWindForceCommand: also with ErrorCode::InvalidArgument if Rate is not more than 0 and finite, or the box has no cell center inside,
     *   or ErrorCode::OutOfRange if a cell of the box is outside the cells of the wind.
     * - RemoveWindForceCommand never fails.
     */
    [[nodiscard]] core::ValidationResult Enqueue(const WindCommand& command);

    /** Applies the queued commands, then advances the wind by StepSeconds. */
    void Step();

    /** Tells profiler where the time of each Step goes, from the next Step. Nothing is told by default. */
    void SetProfiler(const core::Profiler& profiler) { Profiler = profiler; }

    // --- Reading ---

    /**
     * A number that increases whenever the readings may change: at each Step, and each time SetObstacles succeeds.
     * Starts at 0. A reader can keep the number it last saw, and read again only if it changed (e.g. to update a texture).
     */
    [[nodiscard]] uint64_t GetRevision() const { return Revision; }

    /** The ambient wind, as the last Step applied it. */
    [[nodiscard]] FUDO_WIND_API WindVelocity GetAmbientWind() const;

    /** How much of a cell is solid (WindObstacle::SolidShare), or nullptr if the cell is outside the cells of the wind. */
    [[nodiscard]] FUDO_WIND_API const float* TryGetSolidShare(const core::CellCoord& cell) const;

    /**
     * How open the face of a cell toward + along an axis is (WindObstacle::NextOpenShares), or nullptr if the cell is outside the cells of the wind.
     *
     * @param axis core::AxisX, AxisY or AxisZ (asserts otherwise, and gives nullptr).
     */
    [[nodiscard]] const float* TryGetNextOpenShare(const core::CellCoord& cell, int32_t axis) const;

    /**
     * The wind at a position, blended from the faces around it, so it changes smoothly as the position moves (e.g. for leaves in the wind).
     * The ambient wind outside the cells of the wind, for any position (including NaN),
     * and no wind in a cell that is completely solid (a solid share of 1).
     *
     * @note In a cell that is partly solid, it is blended as anywhere else. It drops to 0 at the side of a solid cell.
     */
    [[nodiscard]] FUDO_WIND_API WindVelocity FindVelocity(const core::WorldPos& pos) const;

    /**
     * Writes the wind at the center of every cell, in the order of GetLayout, e.g. to draw it.
     * It is the average of the velocities on the two faces of the cell along each axis, each the average over the face (see the class).
     * A face on the edge of the wind with no cell before it has the ambient wind, times how open the cell leaves it.
     *
     * @param velocities Exactly one for each cell. Another size is a bug (asserts), and nothing is written then.
     */
    FUDO_WIND_API void GetVelocities(std::span<WindVelocity> velocities) const;

  private:
    // The checks of Enqueue for each command

    [[nodiscard]] core::ValidationResult ValidateCommand(const SetAmbientWindCommand& command) const;
    [[nodiscard]] core::ValidationResult ValidateCommand(const SetWindForceCommand& command) const;
    [[nodiscard]] core::ValidationResult ValidateCommand(const RemoveWindForceCommand&) const { return core::MakeSuccess(); }

    void Apply(const SetAmbientWindCommand& command);
    void Apply(const SetWindForceCommand& command);
    void Apply(const RemoveWindForceCommand& command);

    /** The part of a Step where the forces pull the wind. */
    void ApplyForces();

  private:
    WindDesc Desc;

    /** Set by SetProfiler. */
    core::Profiler Profiler;

    core::CommandQueue<WindCommand> Commands;

    /** By their Ids. Ordered, so where forces overlap, they pull in the same order whatever order they were placed in. */
    std::map<uint32_t, PlacedForce> ForcesById;

    /** See GetRevision. */
    uint64_t Revision = 0;

    /** A pointer, so that how the wind is kept stays out of this header. Never null, except in a moved-from object. */
    std::unique_ptr<WindField> Field;
};
} // namespace fudo::wind
