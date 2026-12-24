// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "fudo/core/base/Assert.h"
#include "fudo/core/base/CommandQueue.h"
#include "fudo/core/base/FunctionRef.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/ChangeTracker.h"
#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/grid/DenseChunkedGrid.h"
#include "fudo/core/material/Material.h"
#include "fudo/core/space/CellBox.h"
#include "fudo/core/space/ColumnSpace.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"
#include "fudo/terrain/Api.h"
#include "fudo/terrain/EditCommand.h"
#include "fudo/terrain/TerrainCell.h"

namespace fudo::terrain
{
/**
 * @struct TerrainDesc
 * @brief The settings of a terrain.
 *
 * The values come from external data (UE settings, test code, ...).
 *
 * @note The defaults are intentionally invalid, so a TerrainDesc whose values were never set fails Validate().
 */
struct TerrainDesc
{
    core::GridSpace Space;

    /**
     * How many chunks' latest changes are kept for readers (more than 0, see ChangeTracker).
     * A reader never has to rebuild everything if at most this many chunks changed between two of its reads.
     * If more changed, it may have to.
     */
    int32_t MaxTrackedChunks = 0;
};

/** Fails with ErrorCode::InvalidArgument if Space fails core::Validate or MaxTrackedChunks is not more than 0. */
[[nodiscard]] core::ValidationResult Validate(const TerrainDesc& desc);

/**
 * @struct TerrainChunkChange
 * @brief One changed chunk, given by Terrain::ForEachChangedChunk.
 */
struct TerrainChunkChange
{
    core::ChunkCoord Coord;
    core::ChunkChangeKind Kind;

    /**
     * The chunk's cells if Kind is Changed, std::nullopt if Kind is Removed.
     *
     * @warning Valid only until the terrain is changed (ApplyCommands) or destroyed.
     */
    std::optional<core::ChunkView<TerrainCell>> View;
};

/**
 * @struct TerrainGround
 * @brief The ground in a column of cells, from Terrain::FindGround.
 */
struct TerrainGround
{
    friend bool operator==(const TerrainGround&, const TerrainGround&) = default;

    /** The top of the filled part of the highest solid cell (m). */
    double Height;

    /** The material of that cell. */
    core::MaterialId Material;
};

/**
 * @struct TerrainGap
 * @brief An open space above the ground, given by Terrain::ForEachGap: from the solid ground up to the solid cells over it.
 */
struct TerrainGap
{
    friend bool operator==(const TerrainGap&, const TerrainGap&) = default;

    /** The top of the filled part of the cell under the gap (m). */
    double Floor;

    /** The bottom of the cell over the gap (m). Infinity if there is none, so the gap is open to the sky. */
    double Ceiling;
};

/**
 * @struct TerrainHit
 * @brief The cell that Terrain::Trace found.
 */
struct TerrainHit
{
    core::CellCoord Cell;

    /**
     * The cell before it on the segment, which shares the face the segment entered through
     * (e.g. where to place a material on the hit surface). The same as Cell if the segment starts inside a filled cell.
     */
    core::CellCoord CellBefore;
};

/**
 * @class Terrain
 * @brief The terrain: which material is in each cell, and how much of the cell it fills (TerrainCell).
 *
 * - Every cell starts empty (EmptyMaterialId, Fill 0). Memory is used only for the chunks that were created:
 *   a chunk is created when a cell in it is first set to another material,
 *   and a cell whose chunk does not exist reads as empty.
 *   So the terrain has no size limit, and a reader does not need to know which chunks exist.
 * - Edits are queued with Enqueue and applied together by ApplyCommands at a step boundary,
 *   so the terrain never changes in the middle of a step.
 * - A reader (display, coupling to other modules, ...) keeps the revision it last saw
 *   and gets only the chunks that changed since then with ForEachChangedChunk.
 *
 * Usage:
 * @code
 * if (terrain.Enqueue(SetMaterialCommand{ cell, stoneId }).HasError()) { ... }
 * terrain.ApplyCommands();   // At the step boundary
 *
 * const ChangeReadResult result = terrain.ForEachChangedChunk(lastSeen, [&](const TerrainChunkChange& change) { ... });
 * if (result.NeedsFullRebuild)
 * {
 *     // Rebuild everything from the current state (e.g. GetChunkView for every chunk)
 * }
 * lastSeen = result.Revision;
 * @endcode
 *
 * @note A created chunk is kept even after all its cells become empty again (e.g. by digging).
 * @note Which materials exist is not checked here. The terrain only stores MaterialIds;
 *       the code that owns the MaterialRegistry checks them.
 */
class Terrain
{
  public:
    /** Fails if desc fails Validate. */
    [[nodiscard]] static core::Result<Terrain> Create(const TerrainDesc& desc);

  public:
    // Move-only like the grids, with noexcept moves so a terrain can be stored in a Result.
    // (Some standard libraries do not mark the moves of unordered_map and unordered_set noexcept, because they may allocate.
    // The core is built without exceptions, so an allocation failure stops the program either way.)
    Terrain(const Terrain&) = delete;
    Terrain(Terrain&&) noexcept = default;
    ~Terrain() = default;

  private:
    explicit Terrain(const TerrainDesc& desc);

  public:
    Terrain& operator=(const Terrain&) = delete;
    Terrain& operator=(Terrain&&) noexcept = default;

    /** Fills the chunks directly, without the edit commands (see Serialization.h). */
    friend core::Result<Terrain> Deserialize(const TerrainDesc& desc, const core::MaterialRegistry& materials, std::span<const std::byte> data);

  public:
    [[nodiscard]] const core::GridSpace& GetSpace() const { return Cells.GetSpace(); }

    // --- Editing ---

    /**
     * Queues an edit. It changes nothing until the next ApplyCommands.
     * Fails with ErrorCode::InvalidArgument (and queues nothing) for a FillBoxCommand whose box is empty (Min above Max on an axis):
     * it would change nothing, so it is more likely a mistake than intended.
     */
    [[nodiscard]] core::ValidationResult Enqueue(const EditCommand& command);

    /**
     * Applies the queued edits in the order they were queued, and records the chunks that changed.
     * A chunk is recorded once per call, and setting a cell to the material and fill it already has records nothing.
     *
     * @note Edits queued while applying (none yet, but e.g. by a coupling rule) are kept for the next call.
     */
    void ApplyCommands();

    // --- Reading ---

    /** A cell. Empty if its chunk does not exist. */
    [[nodiscard]] TerrainCell GetCell(const core::CellCoord& cell) const
    {
        const TerrainCell* found = Cells.TryGet(cell);
        return found != nullptr ? *found : TerrainCell{};
    }

    /** The material of a cell. EmptyMaterialId if its chunk does not exist. */
    [[nodiscard]] core::MaterialId GetMaterial(const core::CellCoord& cell) const { return GetCell(cell).Material; }

    /**
     * The ground in a column of cells: the top of the filled part of its highest solid cell (MaterialDef::IsSolid, TerrainCell::Fill),
     * and what it is made of, e.g. to place something on it or to make a mesh of the surface.
     * std::nullopt if the column has no solid cell.
     *
     * The ground is the highest solid surface, so a tunnel or a cave under it makes no difference, and a material on it that is not solid is ignored.
     *
     * @param column    The X and Y of the cells, in the terrain's own cell coordinates.
     * @param materials Tells which materials are solid. Every material in the column must be registered in it.
     */
    [[nodiscard]] FUDO_TERRAIN_API std::optional<TerrainGround> FindGround(
        const core::ColumnCoord& column, const core::MaterialRegistry& materials) const;

    /**
     * Gives fn every gap between the solid cells (MaterialDef::IsSolid) of some columns, seen as one wide column, from the highest to the lowest,
     * e.g. where water can be on and under a bridge.
     *
     * - A height is closed where any of the columns has a solid cell, and the floor of a gap is the highest one at that height.
     *   So a gap goes through all the columns, and nothing gets past a wall thinner than them.
     * - A gap has at least one cell of height that is open in all the columns.
     *   The open part of a partly filled cell right under a solid one is not a gap.
     * - The space under the lowest solid cell is not a gap, since it has no floor. So there are no gaps if the columns have no solid cell.
     *
     * If there are any gaps, the first one is open to the sky, and its floor is the highest ground of the columns (see FindGround).
     *
     * @param columns   The X and Y of the cells, in the terrain's own cell coordinates. Must not be empty (asserts, and gives no gaps).
     * @param materials Tells which materials are solid. Every material in the columns must be registered in it.
     * @param fn        Called as fn(const TerrainGap&).
     * @warning fn must not call ApplyCommands on this terrain.
     * @note Unlike FindGround, it goes through every cell of the columns that is in a chunk, down to the lowest chunk.
     */
    void ForEachGap(const core::ColumnBox& columns, const core::MaterialRegistry& materials, core::FunctionRef<void(const TerrainGap&)> fn) const;

    /**
     * The share of a box of cells that solid materials (MaterialDef::IsSolid) fill, from 0 to 1,
     * e.g. how much of a coarser cell of another grid the terrain blocks.
     * A partly filled cell counts by its TerrainCell::Fill. Cells in no chunk are empty.
     * Exactly 1 if every cell of the box is solid and filled up to its top.
     *
     * @param cells     Must not be empty (asserts, and gives 0).
     * @param materials Tells which materials are solid. Every material in the box must be registered in it.
     * @note The time grows with the number of cells in the box that are in chunks, and with the number of chunks the box touches.
     */
    [[nodiscard]] double GetSolidShare(const core::CellBox& cells, const core::MaterialRegistry& materials) const;

    /**
     * The share of a box of cells, seen through along an axis, that solid materials (MaterialDef::IsSolid) block, from 0 to 1,
     * e.g. how much a face of a coarser cell of another grid is closed to what flows across it.
     * The box is seen through along straight lines, one through each row of cells along the axis,
     * and a line is blocked as far as any cell of its row blocks it:
     * - Along X or Y, a cell blocks the lower part of its side, as high as it is filled (TerrainCell::Fill).
     * - Along Z, a cell blocks all of its bottom, even when it is only partly filled.
     * Cells in no chunk are empty. Exactly 1 if every line is blocked completely, so a wall one cell thick closes the box.
     *
     * @param cells     Must not be empty (asserts, and gives 0).
     * @param axis      core::AxisX, AxisY or AxisZ (asserts otherwise, and gives 0).
     * @param materials Tells which materials are solid. Every material in the box must be registered in it.
     * @note The time grows with the number of cells in the box that are in chunks, and with the number of chunks the box touches.
     *       The memory it uses during the call grows with the number of lines.
     */
    [[nodiscard]] double GetBlockedShare(const core::CellBox& cells, int32_t axis, const core::MaterialRegistry& materials) const;

    /**
     * The first filled cell (any material but EmptyMaterialId) on the segment between two world positions,
     * e.g. to pick the cell the player looks at.
     * std::nullopt if there is none, or if an end is outside the range of cell coordinates (including NaN and infinity).
     *
     * To stop at something else (e.g. only at one material), use core::ForEachCellOnSegment.
     *
     * @note The time grows with the length of the segment in cells, so limit the length.
     * @note A partly filled cell is hit as a whole, also where the segment passes above its filled part.
     */
    [[nodiscard]] FUDO_TERRAIN_API std::optional<TerrainHit> Trace(const core::WorldPos& from, const core::WorldPos& to) const;

    /** The number of chunks that exist, for visiting every chunk with GetChunkView(i) (e.g. to rebuild everything). */
    [[nodiscard]] int32_t GetChunkCount() const { return Cells.GetChunkCount(); }

    /**
     * A view of the i-th chunk, for i in [0, GetChunkCount()).
     *
     * @warning Valid only until the terrain is changed or destroyed.
     */
    [[nodiscard]] core::ChunkView<TerrainCell> GetChunkView(int32_t index) const { return Cells.GetChunkView(index); }

    /**
     * A view of a chunk, or std::nullopt if it does not exist (all its cells are empty then).
     *
     * @warning Valid only until the terrain is changed or destroyed.
     */
    [[nodiscard]] std::optional<core::ChunkView<TerrainCell>> FindChunkView(const core::ChunkCoord& chunk) const
    {
        return Cells.FindChunkView(chunk);
    }

    /** The latest revision. A new reader that builds everything from the current state starts with this value. */
    [[nodiscard]] uint64_t GetRevision() const { return Changes.GetRevision(); }

    /**
     * Gives every chunk that changed after `since` to fn, once per chunk,
     * in the order of their latest changes (see ChangeTracker::ForEachChangedChunk).
     *
     * @param since The revision the reader last saw (0 = since the start). Must not be newer than GetRevision().
     * @param fn    Called as fn(const TerrainChunkChange&). Not called if the result has NeedsFullRebuild.
     *              Enqueue is fine (the edits wait for the next ApplyCommands).
     * @warning fn must not call ApplyCommands on this terrain.
     */
    template <class Fn>
        requires std::invocable<Fn&, const TerrainChunkChange&>
    [[nodiscard]] core::ChangeReadResult ForEachChangedChunk(uint64_t since, Fn&& fn) const
    {
        return Changes.ForEachChangedChunk(since, [this, &fn](const core::ChunkChange& change) {
            TerrainChunkChange terrainChange{ change.Coord, change.Kind, std::nullopt };
            if (change.Kind == core::ChunkChangeKind::Changed)
            {
                // A chunk whose latest change is Changed exists, because only a later removal would remove it
                terrainChange.View = Cells.FindChunkView(change.Coord);
                FUDO_ASSERT_MSG(terrainChange.View.has_value(), "a changed chunk must exist");
            }
            std::invoke(fn, std::as_const(terrainChange));
        });
    }

  private:
    /** The Z of the highest chunk that exists below chunkZ and has cells of the columns, or std::nullopt if there is none. */
    [[nodiscard]] std::optional<int32_t> FindChunkZBelow(const core::ColumnBox& columns, int64_t chunkZ) const;

    /**
     * Writes the highest fill of the solid cells of the columns at each height of the chunks at chunkZ, from the lowest height up.
     * 0 where none is solid.
     *
     * @param fills One for each cell along Z of a chunk.
     */
    void GetHighestSolidFills(
        const core::ColumnBox& columns, int32_t chunkZ, const core::MaterialRegistry& materials, std::span<uint8_t> fills) const;

    void Apply(const SetMaterialCommand& command);
    void Apply(const FillBoxCommand& command);

    /** Creates a chunk of empty cells and returns its cells. The chunk must not exist. */
    std::span<TerrainCell> CreateChunk(const core::ChunkCoord& chunk);

    /** Sets the cells of a chunk from local.Min to local.Max (in the chunk's own coordinates) to a valid cell. */
    void FillChunk(const core::ChunkCoord& chunk, const core::CellBox& local, const TerrainCell& value);

    /** Remembers a chunk changed by the edits being applied, once per chunk, in the order of their first change. */
    void NoteChanged(const core::ChunkCoord& chunk);

  private:
    /** Every cell is valid (IsValid): only the edits and Deserialize write them, and both keep them valid. */
    core::DenseChunkedGrid<TerrainCell> Cells;

    /**
     * The Z of the chunks that exist at each (X, Y), from the highest to the lowest.
     * The terrain has no height limit, so this tells where to look for the ground.
     */
    std::unordered_map<core::ColumnChunkCoord, std::vector<int32_t>, core::ChunkCoordHash> ChunkZsByColumn;

    core::ChangeTracker Changes;
    core::CommandQueue<EditCommand> Commands;

    // The chunks changed by the current ApplyCommands, recorded to Changes at its end.
    // A chunk is recorded once per ApplyCommands even if many of its cells change,
    // so filling a large area does not flood the change log.
    // The vector keeps the order of the first change, so the record does not depend on hash values.
    // Kept as members, so their capacity is reused from step to step.

    /** The changed chunks, in the order of their first change. */
    std::vector<core::ChunkCoord> ChangedChunks;

    /** The same chunks, to tell quickly whether a chunk is already in ChangedChunks. */
    std::unordered_set<core::ChunkCoord, core::ChunkCoordHash> ChangedChunkSet;
};
} // namespace fudo::terrain
