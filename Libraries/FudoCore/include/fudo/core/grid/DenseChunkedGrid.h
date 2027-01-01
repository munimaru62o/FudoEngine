// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "fudo/core/base/Assert.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/FaceStep.h"
#include "fudo/core/space/GridSpace.h"

namespace fudo::core
{
/**
 * @struct ChunkNeighbors
 * @brief The indices of the chunks next to a chunk, by axis. std::nullopt where there is no chunk.
 *
 * @tparam AxisCount 3 for a grid of cells, or 2 for a grid with one value per column.
 */
template <int32_t AxisCount>
struct ChunkNeighbors
{
    /** The chunks toward -. */
    std::array<std::optional<int32_t>, AxisCount> Befores;

    /** The chunks toward +. */
    std::array<std::optional<int32_t>, AxisCount> Nexts;
};

/**
 * @struct CellPlace
 * @brief Where a grid keeps the value of a cell: GetChunkData(Chunk)[Cell].
 *
 * Grids whose chunks were created and removed in the same order have the same places, so one can be used for all of them.
 */
struct CellPlace
{
    /** The index of the cell's chunk, as FindChunkIndex gives it. */
    int32_t Chunk = 0;

    /** The index of the cell in its chunk, as LocalToIndex gives it. */
    int32_t Cell = 0;
};

/**
 * @class DenseChunkedGrid
 * @brief A grid that stores one value of type T per cell, chunk by chunk.
 *
 * "Dense" means dense inside a chunk: a chunk keeps the values of all its cells in one array
 * (in the order of LocalToIndex), so a field that varies from cell to cell (e.g. the depth of the water)
 * can be read and written directly.
 * Only the chunks that were created exist, so memory is used only where the grid has data.
 *
 * The grid is only a container. Tracking which chunks changed is a separate part.
 *
 * Order of the chunks:
 * GetChunkCoord(i) / GetChunkData(i) / GetChunkView(i) for i in [0, GetChunkCount()) visit every chunk once.
 * The order depends only on the sequence of CreateChunk / RemoveChunk calls
 * (not on hash values or memory addresses), so the same calls always give the same order.
 * A new chunk is added at the end. RemoveChunk moves the last chunk into the removed chunk's place.
 *
 * For a field whose cells are all calculated over a fixed area (e.g. the wind), see CellBoxLayout.
 *
 * Usage:
 * @code
 * DenseChunkedGrid<float> grid(space);
 * grid.CreateChunk(ChunkCoord{ 0, 0, 0 }, 0.0f);
 * grid.Set(CellCoord{ 1, 2, 3 }, 1.0f);
 *
 * for (int32_t i = 0; i < grid.GetChunkCount(); ++i)
 * {
 *     const ChunkView<float> view = grid.GetChunkView(i);
 * }
 * @endcode
 *
 * @tparam T         The value of a cell. Must be trivially copyable and not bool (use std::uint8_t instead).
 * @tparam SpaceType GridSpace for a grid of cells, or ColumnSpace for a grid with one value per column.
 *                   It decides the coordinate types, so a cell cannot be passed to a grid of columns by mistake.
 */
template <class T, class SpaceType = GridSpace>
class DenseChunkedGrid
{
    // Cell values are plain data, so a chunk can be copied as raw memory (e.g. to save it or upload it).
    static_assert(std::is_trivially_copyable_v<T>, "DenseChunkedGrid<T>: T must be trivially copyable");
    // std::vector<bool> packs bits and cannot give a span of bool over a chunk's cells. Use std::uint8_t instead.
    static_assert(!std::is_same_v<T, bool>, "DenseChunkedGrid<T>: use std::uint8_t instead of bool");

  public:
    using ValueType = T;
    using CellCoordType = typename SpaceType::CellCoordType;
    using ChunkCoordType = typename SpaceType::ChunkCoordType;
    using CellBoxType = typename SpaceType::CellBoxType;

  private:
    /**
     * @struct Chunk
     * @brief One chunk: its coordinate and the values of its cells, in the order of LocalToIndex.
     */
    struct Chunk
    {
        ChunkCoordType Coord;
        std::vector<T> Cells;
    };

    /** T for a grid, const T for a const grid. */
    template <class Self>
    using ValueOf = std::conditional_t<std::is_const_v<Self>, const T, T>;

  public:
    /** @param space Must have passed Validate(). */
    explicit DenseChunkedGrid(const SpaceType& space)
        : Space(space)
    {
        FUDO_ASSERT_MSG(Validate(space).IsSuccess(), "the space must pass Validate()");
    }

    // A grid can hold a lot of memory, so it is not copied by accident. Moving is cheap.
    // The move is noexcept so that a grid can be stored in a Result.
    // (Some standard libraries do not mark unordered_map's move noexcept, because it may allocate.
    // The core is built without exceptions, so an allocation failure stops the program either way.)
    DenseChunkedGrid(const DenseChunkedGrid&) = delete;
    DenseChunkedGrid(DenseChunkedGrid&&) noexcept = default;
    ~DenseChunkedGrid() = default;

  public:
    DenseChunkedGrid& operator=(const DenseChunkedGrid&) = delete;
    DenseChunkedGrid& operator=(DenseChunkedGrid&&) noexcept = default;

  public:
    [[nodiscard]] const SpaceType& GetSpace() const { return Space; }

    // --- Chunks ---

    [[nodiscard]] int32_t GetChunkCount() const { return static_cast<int32_t>(Chunks.size()); }

    [[nodiscard]] bool HasChunk(const ChunkCoordType& chunk) const { return Lookup.contains(chunk); }

    /** The index of a chunk for the functions that take one (e.g. GetChunkData), or std::nullopt if it does not exist. */
    [[nodiscard]] std::optional<int32_t> FindChunkIndex(const ChunkCoordType& chunk) const
    {
        const auto found = Lookup.find(chunk);
        return found != Lookup.end() ? std::optional(found->second) : std::nullopt;
    }

    /** Finds the chunks that share a face with a chunk, which may itself not exist. */
    [[nodiscard]] ChunkNeighbors<ChunkCoordType::AxisCount> FindNeighbors(const ChunkCoordType& chunk) const
    {
        const auto findAt = [&](const FaceStep& step) {
            const std::optional<ChunkCoordType> neighbor = TryStep(chunk, step);
            return neighbor.has_value() ? FindChunkIndex(*neighbor) : std::nullopt;
        };
        ChunkNeighbors<ChunkCoordType::AxisCount> neighbors;
        for (int32_t axis = 0; axis < ChunkCoordType::AxisCount; ++axis)
        {
            neighbors.Befores[axis] = findAt(FaceStep{ axis, -1 });
            neighbors.Nexts[axis] = findAt(FaceStep{ axis, 1 });
        }
        return neighbors;
    }

    /**
     * Calls fn(index) for a chunk and the chunks that share a face with it: the chunk itself, then those of FindNeighbors, Befores first.
     * Chunks that do not exist, which the chunk itself may be one of, are left out.
     */
    template <class Fn>
        requires std::invocable<Fn&, int32_t>
    void ForEachChunkAndNeighbor(const ChunkCoordType& chunk, Fn&& fn) const
    {
        const auto callIfExists = [&fn](const std::optional<int32_t>& index) {
            if (index.has_value())
            {
                std::invoke(fn, *index);
            }
        };
        const auto [befores, nexts] = FindNeighbors(chunk);
        callIfExists(FindChunkIndex(chunk));
        std::ranges::for_each(befores, callIfExists);
        std::ranges::for_each(nexts, callIfExists);
    }

    /**
     * Whether every cell of the box is in a chunk of the grid. True for an empty box.
     * Stops at the first chunk that is missing, so a huge box takes no longer than the chunks there are.
     */
    [[nodiscard]] bool HasChunksOver(const CellBoxType& cells) const
    {
        if (IsEmpty(cells))
        {
            return true;
        }
        return ForEachCoordWhile(
            CellToChunk(Space, cells.Min), CellToChunk(Space, cells.Max), [this](const ChunkCoordType& chunk) { return HasChunk(chunk); });
    }

    /**
     * Calls fn(index) for the chunks with a cell at most some cells away from a chunk along each axis, along X first, then Y (then Z).
     * Also for the chunk itself. Chunks that do not exist, which the chunk itself may be one of, are left out.
     *
     * @param distance In cells. With 0, only the chunk itself.
     * @warning A negative distance is a bug (asserts). Nothing is called then.
     */
    template <class Fn>
        requires std::invocable<Fn&, int32_t>
    void ForEachChunkAround(const ChunkCoordType& chunk, int32_t distance, Fn&& fn) const
    {
        FUDO_ASSERT_MSG(distance >= 0, "the distance must not be negative");
        if (distance < 0)
        {
            return;
        }
        const int64_t chunkSize = GetChunkSizeInCells(Space);
        const int64_t reach = (distance + chunkSize - 1) / chunkSize;
        ChunkCoordType first = chunk;
        ChunkCoordType last = chunk;
        for (int32_t axis = 0; axis < ChunkCoordType::AxisCount; ++axis)
        {
            // There are no chunks past the range of coordinates
            first[axis] = static_cast<int32_t>(std::max<int64_t>(chunk[axis] - reach, std::numeric_limits<int32_t>::min()));
            last[axis] = static_cast<int32_t>(std::min<int64_t>(chunk[axis] + reach, std::numeric_limits<int32_t>::max()));
        }
        ForEachCoordWhile(first, last, [&](const ChunkCoordType& around) {
            if (const std::optional<int32_t> index = FindChunkIndex(around); index.has_value())
            {
                std::invoke(fn, *index);
            }
            return true;
        });
    }

    /**
     * The cells whose centers are inside a world box (m), when every one of them is in a chunk of the grid.
     * Fails with ErrorCode::InvalidArgument if the box has no cell center inside,
     * or ErrorCode::OutOfRange if one of the cells is in no chunk, or an end of the box is outside the range of cell coordinates.
     */
    [[nodiscard]] Result<CellBoxType> FindCellsInWorldBox(const WorldPos& min, const WorldPos& max) const
    {
        const Result<CellBoxType> cells = WorldBoxToCells(Space, min, max);
        if (cells.HasError())
        {
            return cells;
        }
        if (IsEmpty(*cells))
        {
            return MakeError(ErrorCode::InvalidArgument, "the box has no cell center inside");
        }
        if (!HasChunksOver(*cells))
        {
            return MakeError(ErrorCode::OutOfRange, "a cell of the box is in no chunk");
        }
        return cells;
    }

    /**
     * Creates a chunk with every cell set to initialValue and returns its values (as FindChunkData does).
     *
     * @warning Creating a chunk that already exists is a bug (asserts). The existing chunk is then returned unchanged.
     */
    std::span<T> CreateChunk(const ChunkCoordType& chunk, const T& initialValue)
    {
        const auto [it, inserted] = Lookup.try_emplace(chunk, GetChunkCount());
        FUDO_ASSERT_MSG(inserted, "the chunk already exists");
        if (!inserted)
        {
            return Chunks[static_cast<std::size_t>(it->second)].Cells;
        }
        Chunks.push_back(Chunk{ chunk, std::vector<T>(static_cast<std::size_t>(GetCellsPerChunk(Space)), initialValue) });
        return Chunks.back().Cells;
    }

    /**
     * Removes a chunk.
     * The spans of other chunks stay valid (the arrays themselves are not moved).
     *
     * @note The last chunk moves into the removed chunk's place, so the order of GetChunkCoord(i) changes.
     * @warning Removing a chunk that does not exist is a bug (asserts). Nothing is changed then.
     */
    void RemoveChunk(const ChunkCoordType& chunk)
    {
        const auto it = Lookup.find(chunk);
        FUDO_ASSERT_MSG(it != Lookup.end(), "the chunk does not exist");
        if (it == Lookup.end())
        {
            return;
        }

        const std::size_t index = static_cast<std::size_t>(it->second);
        Lookup.erase(it);
        if (index + 1 != Chunks.size())
        {
            Chunks[index] = std::move(Chunks.back());
            Lookup[Chunks[index].Coord] = static_cast<int32_t>(index);
        }
        Chunks.pop_back();
    }

    /**
     * A chunk's values (GetCellsPerChunk(GetSpace()) of them, in the order of LocalToIndex).
     * Empty if the chunk does not exist. A chunk that exists is never empty.
     *
     * @warning Valid only until the chunk is removed or the grid is destroyed.
     */
    [[nodiscard]] std::span<T> FindChunkData(const ChunkCoordType& chunk) { return FindChunkDataImpl(*this, chunk); }
    [[nodiscard]] std::span<const T> FindChunkData(const ChunkCoordType& chunk) const { return FindChunkDataImpl(*this, chunk); }

    // The i-th chunk, for visiting every chunk (see the order in the class description)

    [[nodiscard]] ChunkCoordType GetChunkCoord(int32_t index) const { return GetChunkImpl(*this, index).Coord; }
    [[nodiscard]] std::span<T> GetChunkData(int32_t index) { return GetChunkImpl(*this, index).Cells; }
    [[nodiscard]] std::span<const T> GetChunkData(int32_t index) const { return GetChunkImpl(*this, index).Cells; }

    // --- Read-only views (see ChunkView.h). Valid as long as the chunk's array (see FindChunkData). ---

    /** A view of a chunk, or std::nullopt if the chunk does not exist. */
    [[nodiscard]] std::optional<ChunkView<T, SpaceType>> FindChunkView(const ChunkCoordType& chunk) const
    {
        const std::span<const T> data = FindChunkData(chunk);
        if (data.empty())
        {
            return std::nullopt;
        }
        return ChunkView<T, SpaceType>(Space, chunk, data);
    }

    /** A view of the i-th chunk, for visiting every chunk. */
    [[nodiscard]] ChunkView<T, SpaceType> GetChunkView(int32_t index) const
    {
        const Chunk& chunk = GetChunkImpl(*this, index);
        return ChunkView<T, SpaceType>(Space, chunk.Coord, chunk.Cells);
    }

    // --- Cells ---

    /** Where the value of a cell is, or std::nullopt if its chunk does not exist. */
    [[nodiscard]] std::optional<CellPlace> FindCellPlace(const CellCoordType& cell) const
    {
        const std::optional<int32_t> chunk = FindChunkIndex(CellToChunk(Space, cell));
        return chunk.has_value() ? std::optional(CellPlace{ *chunk, LocalToIndex(Space, CellToLocal(Space, cell)) }) : std::nullopt;
    }

    /**
     * Where the value of a cell is, for a cell whose chunk exists.
     *
     * @warning A cell in a chunk that does not exist is a bug, as in Get.
     */
    [[nodiscard]] CellPlace GetCellPlace(const CellCoordType& cell) const
    {
        const std::optional<CellPlace> place = FindCellPlace(cell);
        FUDO_ASSERT_MSG(place.has_value(), "the cell's chunk does not exist");
        return *place;
    }

    /** The value of a cell, or nullptr if its chunk does not exist. */
    [[nodiscard]] T* TryGet(const CellCoordType& cell) { return TryGetImpl(*this, cell); }
    [[nodiscard]] const T* TryGet(const CellCoordType& cell) const { return TryGetImpl(*this, cell); }

    /**
     * The value of a cell whose chunk exists.
     *
     * @warning A cell in a chunk that does not exist is a bug (asserts).
     *          The behavior is undefined then if asserts are disabled, like std::vector::operator[].
     */
    [[nodiscard]] const T& Get(const CellCoordType& cell) const
    {
        const T* value = TryGet(cell);
        FUDO_ASSERT_MSG(value != nullptr, "the cell's chunk does not exist");
        return *value;
    }

    /**
     * Sets a cell whose chunk exists.
     *
     * @warning A cell in a chunk that does not exist is a bug (asserts). Nothing is changed then.
     */
    void Set(const CellCoordType& cell, const T& value)
    {
        T* target = TryGet(cell);
        FUDO_ASSERT_MSG(target != nullptr, "the cell's chunk does not exist");
        if (target != nullptr)
        {
            *target = value;
        }
    }

  private:
    /**
     * Calls fn(coord) for each chunk coordinate from first to last, whether the chunk exists or not, until fn returns false.
     *
     * @param last Not before first along any axis.
     * @return Whether fn returned true for all of them.
     */
    template <class Fn>
    static bool ForEachCoordWhile(const ChunkCoordType& first, const ChunkCoordType& last, Fn&& fn)
    {
        // Counts through the chunks like an odometer, X first, so one loop serves both 2 and 3 axes.
        // An axis is stepped only while it is below last, so no coordinate goes past the int32_t range.
        ChunkCoordType chunk = first;
        const ChunkCoordType& current = chunk;
        while (true)
        {
            if (!std::invoke(fn, current))
            {
                return false;
            }
            int32_t axis = 0;
            while (axis < ChunkCoordType::AxisCount && chunk[axis] == last[axis])
            {
                chunk[axis] = first[axis];
                ++axis;
            }
            if (axis == ChunkCoordType::AxisCount)
            {
                return true;
            }
            ++chunk[axis];
        }
    }

    // The const and non-const versions of a public function share one implementation below.
    // Self is DenseChunkedGrid or const DenseChunkedGrid, and the return type follows it
    // (Chunk& / T or const Chunk& / const T, see ValueOf), so no const_cast is needed.
    // (C++23's explicit object parameter, `this auto& self`, does the same, but the core targets C++20.)

    template <class Self>
    [[nodiscard]] static auto& GetChunkImpl(Self& self, int32_t index)
    {
        FUDO_ASSERT_MSG(index >= 0 && index < self.GetChunkCount(), "the chunk index is out of range");
        return self.Chunks[static_cast<std::size_t>(index)];
    }

    template <class Self>
    [[nodiscard]] static std::span<ValueOf<Self>> FindChunkDataImpl(Self& self, const ChunkCoordType& chunk)
    {
        const auto it = self.Lookup.find(chunk);
        if (it == self.Lookup.end())
        {
            return {};
        }
        return self.Chunks[static_cast<std::size_t>(it->second)].Cells;
    }

    template <class Self>
    [[nodiscard]] static ValueOf<Self>* TryGetImpl(Self& self, const CellCoordType& cell)
    {
        const std::span<ValueOf<Self>> data = FindChunkDataImpl(self, CellToChunk(self.Space, cell));
        if (data.empty())
        {
            return nullptr;
        }
        return &data[static_cast<std::size_t>(LocalToIndex(self.Space, CellToLocal(self.Space, cell)))];
    }

  private:
    SpaceType Space;

    /** The chunks, in the order described in the class description. */
    std::vector<Chunk> Chunks;

    /** Each chunk's index in Chunks. */
    std::unordered_map<ChunkCoordType, int32_t, ChunkCoordHash> Lookup;
};
} // namespace fudo::core
