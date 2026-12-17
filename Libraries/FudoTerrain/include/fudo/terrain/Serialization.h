// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <span>

#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"
#include "fudo/terrain/Api.h"
#include "fudo/terrain/Terrain.h"

// Turns the cells of a terrain into bytes and back, e.g. to save a game, or to store a terrain that was made in an editor.
// Reading and writing files is up to the host.
//
// Only the cells are stored: no queued edits and no revisions.
// Terrains with the same cells (material and fill) give the same bytes, whatever edits made them.

namespace fudo::terrain
{
/** The number of bytes that Serialize writes for a terrain. It goes through every cell, like Serialize. */
[[nodiscard]] FUDO_TERRAIN_API std::size_t GetSerializedSize(const Terrain& terrain);

/**
 * Writes the cells of a terrain as bytes. The edits that are still queued are not included.
 *
 * Usage:
 * @code
 * std::vector<std::byte> data(GetSerializedSize(terrain));
 * Serialize(terrain, data);
 * @endcode
 *
 * @param data Where to write. Exactly GetSerializedSize(terrain) bytes; another size is a bug (asserts), and nothing is written then.
 */
FUDO_TERRAIN_API void Serialize(const Terrain& terrain, std::span<std::byte> data);

/**
 * Creates a terrain with the cells that Serialize wrote.
 * To a reader of its changes, every chunk that was stored has changed.
 *
 * Fails with ErrorCode::InvalidArgument if desc fails Validate, or with ErrorCode::InvalidData if data is damaged,
 * was written with another version of the format or another core::GridSpace, has a material that is not registered,
 * or has a cell that is not valid (IsValid in TerrainCell.h).
 *
 * @param materials Every material in data must be registered in it.
 * @note The memory depends on the number of chunks that were stored, and not on the size of data:
 *       a chunk of one kind of cell takes only a few bytes in data.
 */
[[nodiscard]] core::Result<Terrain> Deserialize(const TerrainDesc& desc, const core::MaterialRegistry& materials, std::span<const std::byte> data);
} // namespace fudo::terrain
