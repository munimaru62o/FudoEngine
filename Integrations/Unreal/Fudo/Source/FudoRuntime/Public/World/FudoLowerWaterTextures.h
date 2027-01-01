// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include <span>

#include "FudoLowerWaterTextures.generated.h"

class UTexture2D;

namespace fudo::water
{
class Water;
struct LowerWaterSurfaceColumn;
} // namespace fudo::water

/**
 * @struct FFudoLowerWaterTile
 * @brief The part of the textures of UFudoLowerWaterTextures that has one surface of a chunk.
 */
struct FFudoLowerWaterTile
{
    /** The chunk of the surface (X and Y), and which surface of the chunk it is (Z). Unset while the tile is not used. */
    TOptional<FIntVector> Surface;

    /** The lowest and the highest level of the water in it (cm). */
    float LowestLevel = 0.0f;
    float HighestLevel = 0.0f;
};

/**
 * @class UFudoLowerWaterTextures
 * @brief The water under bridges, in tunnels and in caves as textures, to draw it and to give it to particles. From UFudoWater::GetLowerTextures.
 *
 * A column can have water at several heights, so the textures are not a map of the area like UFudoWater::GetSurfaceTexture.
 * They are made of square tiles, one for each surface of a chunk of the water (see fudo::water::Water::ForEachLowerSurface).
 * A tile has the columns of the chunk and some around it, so the columns next to each other in it are next to each other in the world.
 *
 * Updated after each frame that advanced the Fudo world, before UFudoWorldSubsystem::OnStepped.
 *
 * @note The surface texture and the heights texture are replaced by larger ones when there are more tiles than fit.
 *       So what uses them has to compare them after each step (OnStepped).
 */
UCLASS()
class FUDORUNTIME_API UFudoLowerWaterTextures : public UObject
{
    GENERATED_BODY()

  public:
    /** The water in the columns of the tiles, with the channels of UFudoWater::GetSurfaceTexture. */
    UTexture2D* GetSurfaceTexture() const { return SurfaceTexture; }

    /**
     * Heights in the same columns (cm, as 32-bit floats). A range whose lower end is above its upper end is empty.
     * R to G is where another surface draws the water, like UFudoWater::GetOtherHeightsTexture.
     * B to A is where the places are that get their water from this column (see fudo::water::LowerWaterSurfaceColumn::OwnHeights).
     */
    UTexture2D* GetHeightsTexture() const { return HeightsTexture; }

    /**
     * Where to find the water under the ground of each column, as 32-bit floats. The pixels are the columns of UFudoWater::GetSurfaceTexture.
     * R is the height (cm) of the highest ceiling under the ground, or far below everything if there is none.
     * G, B and A are the pixels of the other two textures that have the water of the column at different heights, or -1:
     * (the row) * (the width of those textures) + (the pixel in the row). Where there are more than three, the others are left out.
     * It is for FudoWaterChooseLowerPixel of FudoWaterColumns.ush.
     *
     * Created at the first call. It stays the same object.
     */
    UTexture2D* GetPixelsTexture();

    [[nodiscard]] const TArray<FFudoLowerWaterTile>& GetTiles() const { return Tiles; }

    /**
     * The area that the whole surface texture would cover if the pixels of a tile in use are at its columns, seen from above (cm).
     * With it, a shader reads the tile like UFudoWater::GetSurfaceTexture with its bounds.
     */
    [[nodiscard]] FBox2D GetTileBounds(int32 tile) const;

    /** The columns along one side of a chunk of the water. */
    [[nodiscard]] int32 GetChunkColumns() const { return ChunkColumns; }

    /** cm. */
    [[nodiscard]] double GetColumnSize() const { return ColumnSize; }

  private:
    /**
     * Prepares the textures, with the water as it is now.
     *
     * @param firstColumn  The column at the first pixel of UFudoWater::GetSurfaceTexture.
     * @param columnCounts The size of that texture.
     * @return False if the chunks are too large for a texture (logged). Nothing else must be called then.
     */
    bool SetUp(const fudo::water::Water& water, const FIntPoint& firstColumn, const FIntPoint& columnCounts);

    /** Brings the textures up to date with the water. Only the surfaces that have changed are made again. */
    void Update(const fudo::water::Water& water);

    /** The tile of a surface, or an unused one that has it from now on. INDEX_NONE if there is no more room in the textures. */
    int32 FindOrAddTile(const FIntVector& surface);

    /** Frees the tiles of a surface and of those after it in the same chunk, if they have any. */
    void RemoveTilesFrom(FIntVector surface);

    /** Writes a surface into the pixels of a tile. */
    void WriteTile(int32 index, std::span<const fudo::water::LowerWaterSurfaceColumn> columns);

    /** Writes the pixels into the textures. Makes larger ones first if there are more tiles than fit. */
    void WriteTextures();

    /** Writes the pixels texture, if it was created. Needed only after a surface got or lost its tile or a place, or the ground changed. */
    void WritePixelsTexture();

    /** Finds the highest ceiling under the ground in each column. */
    void UpdateCeilings(const fudo::water::Water& water);

    /** The pixels along X of the surface and heights textures. */
    [[nodiscard]] int32 GetTextureWidth() const { return TilesPerRow * TileColumns; }

    /** The first pixel of a tile in the textures. */
    [[nodiscard]] FIntPoint GetFirstPixel(int32 tile) const { return FIntPoint(tile % TilesPerRow, tile / TilesPerRow) * TileColumns; }

    /** The first column of a tile, in the border around its chunk. */
    [[nodiscard]] FIntPoint GetFirstColumn(const FIntVector& surface) const;

  private:
    UPROPERTY()
    TObjectPtr<UTexture2D> SurfaceTexture;

    UPROPERTY()
    TObjectPtr<UTexture2D> HeightsTexture;

    /** Null until GetPixelsTexture is called. */
    UPROPERTY()
    TObjectPtr<UTexture2D> PixelsTexture;

    /** They keep their places when their surfaces go away, for the next ones. */
    TArray<FFudoLowerWaterTile> Tiles;

    /** The tiles in use. */
    TMap<FIntVector, int32> TilesBySurface;

    // The pixels of all tiles. Rows are added at the end, so the pixels of a tile stay where they are

    TArray<FLinearColor> SurfacePixels;
    TArray<FLinearColor> HeightsPixels;

    /** The revision of the water that the tiles are from. */
    uint64 SurfacesRevision = 0;

    /** The R of the pixels texture. */
    TArray<float> Ceilings;

    /** The ground revision of the water that Ceilings are from. */
    uint64 CeilingsRevision = 0;

    FIntPoint FirstColumn = FIntPoint::ZeroValue;
    FIntPoint ColumnCounts = FIntPoint::ZeroValue;

    /** The columns along one side of a tile. */
    int32 TileColumns = 0;

    /** The tiles in one row of the textures. */
    int32 TilesPerRow = 0;

    /** The rows of tiles that the textures can have. */
    int32 MaxTileRows = 0;

    int32 ChunkColumns = 0;
    double ColumnSize = 0.0;

    /** Whether the pixels texture has to be written again, since a surface got or lost its tile or a place in it. */
    bool HavePlacesChanged = false;

    /** Whether the limit of the tiles was reported already, so it is not at each step. */
    bool HasReportedFull = false;

    // It creates and updates this
    friend class UFudoWater;
};
