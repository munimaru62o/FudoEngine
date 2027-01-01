// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/terrain/Serialization.h"

#include <algorithm>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

#include "fudo/core/base/Assert.h"
#include "fudo/core/grid/ChunkView.h"
#include "fudo/core/space/Coord.h"
#include "fudo/core/space/GridSpace.h"

// The format. Every number is little-endian:
//
//   uint32   Magic
//   uint32   FormatVersion
//   uint64   GridSpace::CellSize, as the bits of a double
//   uint32   GridSpace::ChunkShift
//   uint32   The number of chunks
//   Each chunk, in the order of IsBefore. Chunks with only empty cells are left out:
//     int32    X, Y and Z of its coordinate
//     Runs of the same cells, until all cells of the chunk are covered (in the order of core::LocalToIndex):
//       uint16   The material
//       uint8    The fill
//       uint32   The number of cells, more than 0

namespace fudo::terrain
{
namespace
{
/** "FUDT" (Fudo Terrain) in ASCII, as written in little-endian. */
constexpr uint32_t Magic = 0x54445546;

/** Increase it with every change of the format, so data in another format is rejected instead of read wrongly. */
constexpr uint32_t FormatVersion = 2;

/**
 * @class ByteWriter
 * @brief Writes numbers one after another into bytes, or only counts the bytes if it has none to write to.
 */
class ByteWriter
{
  public:
    /** @param data Empty to only count the bytes. Otherwise it must have room for everything that is written. */
    explicit ByteWriter(std::span<std::byte> data)
        : Data(data)
    {
    }

  public:
    template <std::unsigned_integral T>
    void Write(T value)
    {
        if (!Data.empty())
        {
            for (std::size_t i = 0; i < sizeof(T); ++i)
            {
                Data[Size + i] = static_cast<std::byte>((uint64_t{ value } >> (8 * i)) & 0xFF);
            }
        }
        Size += sizeof(T);
    }

    void WriteSigned(int32_t value) { Write(static_cast<uint32_t>(value)); }

    /** The number of bytes written so far. */
    [[nodiscard]] std::size_t GetSize() const { return Size; }

  private:
    std::span<std::byte> Data;
    std::size_t Size = 0;
};

/**
 * @class ByteReader
 * @brief Reads the numbers that ByteWriter wrote.
 *
 * Reading past the end gives 0, and HasReadPastEnd is true from then on, so it can be checked once after several reads.
 */
class ByteReader
{
  public:
    explicit ByteReader(std::span<const std::byte> data)
        : Remaining(data)
    {
    }

  public:
    template <std::unsigned_integral T>
    [[nodiscard]] T Read()
    {
        if (Remaining.size() < sizeof(T))
        {
            Remaining = {};
            IsPastEnd = true;
            return T{ 0 };
        }
        uint64_t value = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i)
        {
            value |= std::to_integer<uint64_t>(Remaining[i]) << (8 * i);
        }
        Remaining = Remaining.subspan(sizeof(T));
        return static_cast<T>(value);
    }

    [[nodiscard]] int32_t ReadSigned() { return static_cast<int32_t>(Read<uint32_t>()); }

    [[nodiscard]] bool HasReadPastEnd() const { return IsPastEnd; }
    [[nodiscard]] bool IsAtEnd() const { return Remaining.empty(); }

  private:
    std::span<const std::byte> Remaining;
    bool IsPastEnd = false;
};

/** The order of the chunks in the data, so it does not depend on the order in which they were created. */
bool IsBefore(const core::ChunkCoord& a, const core::ChunkCoord& b)
{
    return std::tie(a.Z, a.Y, a.X) < std::tie(b.Z, b.Y, b.X);
}

/** The chunks to write, sorted. */
std::vector<core::ChunkCoord> GetStoredChunks(const Terrain& terrain)
{
    std::vector<core::ChunkCoord> chunks;
    for (int32_t i = 0; i < terrain.GetChunkCount(); ++i)
    {
        const core::ChunkView<TerrainCell> view = terrain.GetChunkView(i);
        const std::span<const TerrainCell> cells = view.GetData();
        // A chunk stays in the terrain after everything in it was dug away, but a missing chunk reads the same
        if (std::ranges::any_of(cells, [](const TerrainCell& cell) { return cell != TerrainCell{}; }))
        {
            chunks.push_back(view.GetCoord());
        }
    }
    std::ranges::sort(chunks, IsBefore);
    return chunks;
}

void WriteRuns(ByteWriter& writer, std::span<const TerrainCell> cells)
{
    for (auto runBegin = cells.begin(); runBegin != cells.end();)
    {
        const auto runEnd = std::find_if(runBegin, cells.end(), [&](const TerrainCell& cell) { return cell != *runBegin; });
        writer.Write(runBegin->Material);
        writer.Write(runBegin->Fill);
        writer.Write(static_cast<uint32_t>(runEnd - runBegin));
        runBegin = runEnd;
    }
}

void WriteTerrain(ByteWriter& writer, const Terrain& terrain)
{
    const std::vector<core::ChunkCoord> chunks = GetStoredChunks(terrain);
    writer.Write(Magic);
    writer.Write(FormatVersion);
    writer.Write(std::bit_cast<uint64_t>(terrain.GetSpace().CellSize));
    writer.Write(static_cast<uint32_t>(terrain.GetSpace().ChunkShift));
    writer.Write(static_cast<uint32_t>(chunks.size()));
    for (const core::ChunkCoord& chunk : chunks)
    {
        writer.WriteSigned(chunk.X);
        writer.WriteSigned(chunk.Y);
        writer.WriteSigned(chunk.Z);
        WriteRuns(writer, terrain.FindChunkView(chunk)->GetData());
    }
}

core::ValidationResult ReadRuns(ByteReader& reader, const core::MaterialRegistry& materials, std::span<TerrainCell> cells)
{
    while (!cells.empty())
    {
        const core::MaterialId material = reader.Read<core::MaterialId>();
        const uint8_t fill = reader.Read<uint8_t>();
        const uint32_t count = reader.Read<uint32_t>();
        if (reader.HasReadPastEnd())
        {
            return core::MakeError(core::ErrorCode::InvalidData, "the terrain data ends too early");
        }
        if (count == 0 || count > cells.size())
        {
            return core::MakeError(core::ErrorCode::InvalidData, "the terrain data has a run of cells that does not fit in its chunk");
        }
        if (!materials.IsRegistered(material))
        {
            return core::MakeError(core::ErrorCode::InvalidData, "the terrain data has a material that is not registered");
        }
        const TerrainCell cell{ material, fill };
        if (!IsValid(cell))
        {
            return core::MakeError(core::ErrorCode::InvalidData, "the terrain data has a cell that is empty with a fill, or filled with nothing");
        }
        std::ranges::fill(cells.first(count), cell);
        cells = cells.subspan(count);
    }
    return core::MakeSuccess();
}
} // namespace

std::size_t GetSerializedSize(const Terrain& terrain)
{
    ByteWriter counter{ std::span<std::byte>{} };
    WriteTerrain(counter, terrain);
    return counter.GetSize();
}

void Serialize(const Terrain& terrain, std::span<std::byte> data)
{
    const bool hasRightSize = data.size() == GetSerializedSize(terrain);
    FUDO_ASSERT_MSG(hasRightSize, "data must have GetSerializedSize bytes");
    if (!hasRightSize)
    {
        return;
    }
    ByteWriter writer(data);
    WriteTerrain(writer, terrain);
}

core::Result<Terrain> Deserialize(const TerrainDesc& desc, const core::MaterialRegistry& materials, std::span<const std::byte> data)
{
    core::Result<Terrain> terrain = Terrain::Create(desc);
    if (terrain.HasError())
    {
        return terrain;
    }

    // --- Header ---
    ByteReader reader(data);
    if (reader.Read<uint32_t>() != Magic)
    {
        return core::MakeError(core::ErrorCode::InvalidData, "the data is not a terrain");
    }
    if (reader.Read<uint32_t>() != FormatVersion)
    {
        return core::MakeError(core::ErrorCode::InvalidData, "the terrain data has another version of the format");
    }
    const double cellSize = std::bit_cast<double>(reader.Read<uint64_t>());
    const uint32_t chunkShift = reader.Read<uint32_t>();
    const uint32_t chunkCount = reader.Read<uint32_t>();
    if (reader.HasReadPastEnd())
    {
        return core::MakeError(core::ErrorCode::InvalidData, "the terrain data ends too early");
    }
    if (cellSize != desc.Space.CellSize || chunkShift != static_cast<uint32_t>(desc.Space.ChunkShift))
    {
        return core::MakeError(core::ErrorCode::InvalidData, "the terrain data has another GridSpace than TerrainDesc::Space");
    }

    // --- Chunks ---
    std::optional<core::ChunkCoord> previous;
    for (uint32_t i = 0; i < chunkCount; ++i)
    {
        const int32_t x = reader.ReadSigned();
        const int32_t y = reader.ReadSigned();
        const int32_t z = reader.ReadSigned();
        if (reader.HasReadPastEnd())
        {
            return core::MakeError(core::ErrorCode::InvalidData, "the terrain data ends too early");
        }
        const core::ChunkCoord chunk{ x, y, z };
        if (!core::IsChunkInCellRange(desc.Space, chunk))
        {
            return core::MakeError(core::ErrorCode::InvalidData, "the terrain data has a chunk outside the range of cell coordinates");
        }
        // Also finds a chunk that is stored twice
        if (previous.has_value() && !IsBefore(*previous, chunk))
        {
            return core::MakeError(core::ErrorCode::InvalidData, "the chunks of the terrain data are not in order");
        }
        previous = chunk;

        if (const core::ValidationResult read = ReadRuns(reader, materials, terrain->CreateChunk(chunk)); read.HasError())
        {
            return core::Unexpected{ read.GetError() };
        }
        terrain->ChangedChunks.Add(chunk);
    }
    if (!reader.IsAtEnd())
    {
        return core::MakeError(core::ErrorCode::InvalidData, "the terrain data goes on after its last chunk");
    }

    // Nothing is queued, so this only records the changed chunks
    terrain->ApplyCommands();
    return terrain;
}
} // namespace fudo::terrain
