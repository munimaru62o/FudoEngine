// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <span>

#include "fudo/core/base/CommandQueue.h"
#include "fudo/core/base/Profiler.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/sim/Api.h"
#include "fudo/sim/wind/WindCommand.h"
#include "fudo/sim/wind/WindObstacle.h"
#include "fudo/sim/wind/WindVelocity.h"

namespace fudo::sim
{
/**
 * The fastest wind, along each axis (m/s). Far beyond any real wind,
 * and far below the largest float, so nothing overflows in the calculation.
 */
inline constexpr float MaxWindSpeed = 1000.0f;

/** The most times that one Step may refine the pressure. More would take far longer than a step of a game. */
inline constexpr int32_t MaxPressureIterations = 1000;

// The range of the cell size of the wind (m), narrower than the one of every GridSpace,
// since the wind is calculated in float with the cell size and its square.
// Within it, even with MaxWindSpeed on every face, the divergence (up to 6 * MaxWindSpeed / CellSize),
// the square of the cell size and the pressure (up to about 6 * MaxWindSpeed * CellSize) all stay far below the largest float,
// and far above the smallest one. Wind cells are meant to be a few meters.

inline constexpr double MinWindCellSize = 1.0 / 1024.0;
inline constexpr double MaxWindCellSize = 1024.0;

/**
 * Faces less open than this are closed (see Wind::SetObstacles).
 * The pressure of a cell is divided by how open its faces are, so a face open by almost nothing would make it overflow.
 * With this, the pressure stays within about 1000 times the bound above, far below the largest float.
 */
inline constexpr float MinOpenShare = 0.001f;

/**
 * @struct WindDesc
 * @brief The settings of the wind.
 *
 * The values come from external data (UE settings, test code, ...).
 *
 * @note The defaults are intentionally invalid, so a WindDesc whose values were never set fails Validate().
 */
struct WindDesc
{
    /** Its CellSize from MinWindCellSize to MaxWindCellSize. */
    core::GridSpace Space;

    /**
     * The time that one Step advances (s). More than 0.
     * It can be long (e.g. half a second) for a wind that needs little detail:
     * the advection stays stable, and only smooths the wind more.
     */
    double StepSeconds = 0.0;

    /**
     * How many times one Step refines the pressure that keeps the air from piling up or thinning out. 1 to MaxPressureIterations.
     * More iterations keep it closer to even, e.g. around obstacles and when the ambient wind changes, and cost more.
     * Each one reaches a cell or two further, so a region many cells across needs many to respond as a whole.
     */
    int32_t PressureIterations = 0;

    /** The wind when the wind is created, until a SetAmbientWindCommand changes it. Each component within MaxWindSpeed. */
    WindVelocity AmbientWind;
};

/** Fails with ErrorCode::InvalidArgument if a value breaks its rule, including a cell size outside MinWindCellSize to MaxWindCellSize. */
[[nodiscard]] FUDO_SIM_API core::ValidationResult Validate(const WindDesc& desc);

/**
 * @class Wind
 * @brief The wind: how fast the air moves in each cell of a 3D grid.
 *
 * Each step, the wind carries itself along (semi-Lagrangian advection),
 * then the pressure pushes the air from where it piles up to where it thins out,
 * so as much air flows into each cell as out of it (projection, as in the stable fluids of Jos Stam).
 *
 * - The velocities are on the faces between the cells: the X velocity of a cell is on its face toward +X, and so on.
 * - Wind exists only in the chunks made with CreateChunk.
 * - The cells with a missing neighbor on any side are the edge of the wind, and hold the ambient wind.
 *   Where it blows into the region, the faces from the edge into the region hold it too, so it pushes the air in.
 *   Where it blows out, the edge has no pressure, so the air flows out freely.
 *   Make the chunks a little larger than the place to watch: the wind right next to the edge is less real.
 * - Solid things (e.g. the terrain) can be in the way (SetObstacles): how much of each cell they fill, and how open each face is.
 *   The air flows through only that much of a face, and a face that is fully closed has no wind.
 *   A face at the edge of the wind with no cell before it is as open as the cell leaves it.
 * - The ambient wind is changed with Enqueue, and the next Step applies it.
 *   Fans (SetWindFanCommand) keep the wind in a box at a velocity, from the next Step until they are removed.
 * - The readings (FindVelocity, GetVelocities) give the average velocity over each face: the velocity through its open part,
 *   times how open it is. So the wind weakens smoothly toward a face that is nearly closed, and is 0 on a face that is fully closed.
 *   They change only when GetRevision changes.
 *
 * Usage:
 * @code
 * Result<Wind> wind = Wind::Create(desc);
 * if (wind.HasError()) { ... }
 *
 * wind->CreateChunk(ChunkCoord{ 0, 0, 0 });
 * wind->SetObstacles(groundCells, groundObstacles);   // e.g. from the terrain
 * wind->Enqueue(SetAmbientWindCommand{ WindVelocity{ 5.0f, 0.0f, 0.0f } });
 * wind->Step();
 * const WindVelocity velocity = wind->FindVelocity(pos);
 * @endcode
 */
class Wind
{
  private:
    using FloatGrid = core::DenseChunkedGrid<float, core::GridSpace>;
    using FlagGrid = core::DenseChunkedGrid<std::uint8_t, core::GridSpace>;

    /**
     * @struct CellPressureWeights
     * @brief How much the pressure of each neighbor of a cell counts when the pressure of the cell is refined (see wind::RelaxPressure).
     *
     * They depend only on what is solid and on which faces hold the ambient wind, so they are worked out once per Step,
     * and not in every iteration.
     */
    struct CellPressureWeights
    {
        /**
         * How open the faces of the cell toward -X, -Y and -Z are (see SetObstacles),
         * or 0 for a face whose velocity the pressure does not change (one that holds the ambient wind).
         */
        std::array<float, 3> Befores;

        /** The same toward +X, +Y and +Z. */
        std::array<float, 3> Nexts;

        /** The sum of the six. 0 in a cell whose pressure is not refined (at the edge of the wind, or with every face closed). */
        float Sum;
    };

    using PressureWeightsGrid = core::DenseChunkedGrid<CellPressureWeights, core::GridSpace>;

    /**
     * @struct PlacedFan
     * @brief A fan placed with SetWindFanCommand.
     */
    struct PlacedFan
    {
        /** Never empty, and every cell is in a chunk. */
        core::CellBox Cells;
        WindVelocity Wind;
    };

  public:
    /** Fails if desc fails Validate. */
    [[nodiscard]] static core::Result<Wind> Create(const WindDesc& desc);

  public:
    // Move-only like the grids, with noexcept moves so the wind can be stored in a Result
    Wind(const Wind&) = delete;
    Wind(Wind&&) noexcept = default;
    ~Wind() = default;

  private:
    explicit Wind(const WindDesc& desc);

  public:
    Wind& operator=(const Wind&) = delete;
    Wind& operator=(Wind&&) noexcept = default;

  public:
    [[nodiscard]] const core::GridSpace& GetSpace() const { return Desc.Space; }

    // --- The region ---

    /**
     * Adds a chunk with the ambient wind in all of its cells. From the next Step, the wind moves between it and the chunks next to it.
     * Fails with ErrorCode::AlreadyExists if the chunk exists, or ErrorCode::OutOfRange if its cells are outside the range of cell coordinates.
     */
    [[nodiscard]] core::ValidationResult CreateChunk(const core::ChunkCoord& chunk);

    /**
     * Sets how much solid things (e.g. the terrain) are in the way in each cell of a box, and on its faces toward +X, +Y and +Z.
     * It counts from the next Step. A new chunk starts with every cell open.
     *
     * Fails (and sets nothing) with ErrorCode::InvalidArgument if the box is empty,
     * if obstacles does not have one for each cell of the box, or if a share in them is not from 0 to 1 (including NaN),
     * or with ErrorCode::OutOfRange if a cell of the box is in no chunk.
     *
     * @param obstacles The obstacles of the cells of the box, along X first, then Y, then Z.
     * @note The faces toward -X, -Y and -Z of the box belong to the cells before it, and are not changed.
     * @note A face less open than MinOpenShare is kept closed (0), e.g. a gap of a few terrain cells in a large wall.
     */
    [[nodiscard]] core::ValidationResult SetObstacles(const core::CellBox& cells, std::span<const WindObstacle> obstacles);

    // --- Changing the wind ---

    /**
     * Queues a command. It changes nothing until the next Step.
     *
     * Fails (and queues nothing):
     * - SetAmbientWindCommand and SetWindFanCommand: with ErrorCode::InvalidArgument if a component of the wind is not within MaxWindSpeed
     *   (including NaN).
     * - SetWindFanCommand: also with ErrorCode::OutOfRange if a cell of the box is in no chunk,
     *   or ErrorCode::InvalidArgument if the box has no cell center inside.
     * - RemoveWindFanCommand never fails.
     */
    [[nodiscard]] core::ValidationResult Enqueue(const WindCommand& command);

    /** Applies the queued commands, then advances the wind by StepSeconds. */
    void Step();

    /** Tells profiler where the time of each Step goes, from the next Step. Nothing is told by default. */
    void SetProfiler(const core::Profiler& profiler) { Profiler = profiler; }

    // --- Reading ---

    /**
     * A number that increases whenever the readings may change: at each Step, and each time a chunk is created or SetObstacles succeeds.
     * Starts at 0. A reader can keep the number it last saw, and read again only if it changed (e.g. to update a texture).
     */
    [[nodiscard]] uint64_t GetRevision() const { return Revision; }

    /** The ambient wind, as the last Step applied it. */
    [[nodiscard]] WindVelocity GetAmbientWind() const { return AmbientWind; }

    /** How much of a cell is solid (WindObstacle::SolidShare), or nullptr if the cell is in no chunk. */
    [[nodiscard]] const float* TryGetSolidShare(const core::CellCoord& cell) const { return SolidShares.TryGet(cell); }

    /**
     * How open the face of a cell toward + along an axis is (WindObstacle::NextOpenShares), or nullptr if the cell is in no chunk.
     *
     * @param axis 0, 1 or 2 for X, Y or Z (asserts otherwise, and gives nullptr).
     */
    [[nodiscard]] const float* TryGetNextOpenShare(const core::CellCoord& cell, int32_t axis) const;

    /**
     * The wind at a position, blended from the faces around it, so it changes smoothly as the position moves (e.g. for leaves in the wind).
     * The ambient wind outside the chunks of the wind, for any position (including NaN),
     * and no wind in a cell that is completely solid (a solid share of 1).
     *
     * @note In a cell that is partly solid, it is blended as anywhere else. It drops to 0 at the side of a solid cell.
     */
    [[nodiscard]] FUDO_SIM_API WindVelocity FindVelocity(const core::WorldPos& pos) const;

    // Every chunk at once, for i in [0, GetChunkCount()), e.g. to draw the wind.

    [[nodiscard]] int32_t GetChunkCount() const { return VelocitiesX.GetChunkCount(); }

    [[nodiscard]] core::ChunkCoord GetChunkCoord(int32_t index) const { return VelocitiesX.GetChunkCoord(index); }

    /**
     * Writes the wind at the center of each cell of the i-th chunk, in the order of LocalToIndex, e.g. to draw it.
     * It is the average of the velocities on the two faces of the cell along each axis, each the average over the face (see the class).
     * A face on the edge of the wind with no cell before it has the ambient wind, times how open the cell leaves it.
     *
     * @param velocities Exactly GetCellsPerChunk(GetSpace()) of them. Another size is a bug (asserts), and nothing is written then.
     */
    FUDO_SIM_API void GetVelocities(int32_t index, std::span<WindVelocity> velocities) const;

  private:
    /**
     * The cells of the box of a fan.
     * Fails with ErrorCode::OutOfRange if a cell of it is in no chunk, or ErrorCode::InvalidArgument if it has no cell.
     */
    [[nodiscard]] core::Result<core::CellBox> FindCells(const core::WorldPos& min, const core::WorldPos& max) const;

    // The parts of a Step, in order. Each visits every cell,
    // and reads only what the parts before it wrote, so the result does not depend on the order of the chunks.
    // (SolvePressures writes the pressures in place, but in two halves that read only each other, so it does not either.)

    void UpdateInteriors();
    void ApplyCommands();
    void UpdateFanFaces();
    void Advect();
    void SetFixedFaces();
    void SetFanVelocities();
    void UpdateDivergences();
    void UpdatePressureWeights();
    void SolvePressures();
    void SubtractPressureGradients();

  private:
    WindDesc Desc;

    /** Set by SetProfiler. */
    core::Profiler Profiler;

    /** The ambient wind that the edges hold, from the WindDesc or the last SetAmbientWindCommand applied. */
    WindVelocity AmbientWind;

    core::CommandQueue<WindCommand> Commands;

    /** By their Ids. Ordered, so where fans overlap, the one with the larger Id is applied last and wins. */
    std::map<uint32_t, PlacedFan> FansById;

    /** Whether a chunk was created since the last Step, so Interiors has to be updated. */
    bool HasNewChunks = false;

    /** Whether a fan or a chunk was added or removed since the last Step, so FanFaces has to be updated. */
    bool AreFanFacesStale = false;

    /** See GetRevision. */
    uint64_t Revision = 0;

    // One value per cell in each grid.
    // Every grid has the same chunks, created in the same order, so the i-th chunk is the same one in all of them.

    /** The velocity on the face of the cell toward +X (m/s). The face toward -X belongs to the cell before it. */
    FloatGrid VelocitiesX;

    /** The same toward +Y. */
    FloatGrid VelocitiesY;

    /** The same toward +Z. */
    FloatGrid VelocitiesZ;

    // The velocities after the advection of a Step, before they replace the ones above. Only used during a Step.

    FloatGrid AdvectedVelocitiesX;
    FloatGrid AdvectedVelocitiesY;
    FloatGrid AdvectedVelocitiesZ;

    /**
     * How much more air flows out of the cell than into it, per second (1/s). Only used during a Step.
     * 0 in the cells at the edge of the wind, which are not kept even.
     */
    FloatGrid Divergences;

    /**
     * The pressure of the cell, times StepSeconds and divided by the density of the air (m^2/s), so a Step subtracts its difference
     * between two cells, divided by CellSize, from the velocity on their face.
     * 0 in the cells at the edge of the wind, and in the cells whose faces are all closed.
     * Kept between steps, so the next Step starts from it and needs fewer iterations.
     */
    FloatGrid Pressures;

    /** Worked out at each Step from the open shares, Interiors and the ambient wind. Only used during a Step. */
    PressureWeightsGrid PressureWeights;

    /** How much of the cell solid things fill, from 0 (open) to 1 (solid). Set by SetObstacles. */
    FloatGrid SolidShares;

    /** How open the face of the cell toward +X is, from 0 (closed) to 1 (open). Set by SetObstacles. */
    FloatGrid OpenSharesX;

    /** The same toward +Y. */
    FloatGrid OpenSharesY;

    /** The same toward +Z. */
    FloatGrid OpenSharesZ;

    /**
     * 1 if the cell has a neighbor on every side, and 0 at the edge of the wind. Updated at the next Step after a chunk is created.
     * A cell never goes back to the edge, since chunks are never removed.
     */
    FlagGrid Interiors;

    /**
     * Which faces of the cell a fan holds: bit 0, 1 and 2 for the faces toward +X, +Y and +Z.
     * Updated at the next Step after a fan or a chunk is added or removed.
     */
    FlagGrid FanFaces;
};
} // namespace fudo::sim
