// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "fudo/water/WaterVelocity.h"

#include "FudoTopWaterTextures.generated.h"

class UTexture2D;

namespace fudo::water
{
class Water;
} // namespace fudo::water

/**
 * @class UFudoTopWaterTextures
 * @brief The water on top of the ground as textures, with one pixel for each column of the area. For UFudoWater::GetSurfaceTexture.
 *
 * The water under it is in UFudoLowerWaterTextures.
 */
UCLASS()
class UFudoTopWaterTextures : public UObject
{
    GENERATED_BODY()

  public:
    /**
     * Makes the surface texture, with the water as it is now.
     *
     * @param firstColumn  The column at the lowest X and Y of the area.
     * @param columnCounts The columns of the area along X and Y. The water must have a chunk everywhere in it.
     * @return False if the area has more columns than a texture can have (logged). Nothing else must be called then.
     */
    bool SetUp(const fudo::water::Water& water, const FIntPoint& firstColumn, const FInt64Point& columnCounts);

    /** Makes the other heights texture, if there is none yet. */
    void CreateOtherHeights(const fudo::water::Water& water);

    /** Brings the textures up to date with the water. Only what has changed is written. */
    void Update(const fudo::water::Water& water);

    // See the functions of UFudoWater with the same names

    void BeginDrawingLowerSurface(const fudo::water::Water& water);
    void EndDrawingLowerSurface(const fudo::water::Water& water);

    /** See UFudoWater::GetSurfaceTexture. */
    [[nodiscard]] UTexture2D* GetSurfaceTexture() const { return SurfaceTexture; }

    /** See UFudoWater::GetOtherHeightsTexture. Null until CreateOtherHeights is called. */
    [[nodiscard]] UTexture2D* GetOtherHeightsTexture() const { return OtherHeightsTexture; }

    /** The size of the textures: the columns of the area along X and Y. */
    [[nodiscard]] FIntPoint GetColumnCounts() const { return ColumnCounts; }

  private:
    /** Writes the chunks that changed since the last time into the surface texture. The first time, all of them. */
    void UpdateSurface(const fudo::water::Water& water);

    /**
     * Writes the water of a chunk into pixels for the surface texture.
     *
     * @param pixels     Those of the columns from firstColumn on.
     * @param width      The number of columns along X in pixels.
     * @param velocities Only to not allocate them for each chunk: one for each column of a chunk.
     */
    static void WriteSurfacePixels(const fudo::water::Water& water, int32 chunk, const FIntPoint& firstColumn, int32 width,
        TArrayView<FLinearColor> pixels, TArrayView<fudo::water::WaterVelocity> velocities);

    /** Writes the heights that the lower surfaces are drawn at into their texture, if it was created. */
    void WriteOtherHeights(const fudo::water::Water& water);

  private:
    UPROPERTY()
    TObjectPtr<UTexture2D> SurfaceTexture;

    /** Null until CreateOtherHeights is called. */
    UPROPERTY()
    TObjectPtr<UTexture2D> OtherHeightsTexture;

    FIntPoint FirstColumn = FIntPoint::ZeroValue;
    FIntPoint ColumnCounts = FIntPoint::ZeroValue;

    /** The index in the water of the chunk at each place of the area, along X first, then Y. */
    TArray<int32> ChunkIndices;

    /** The revision of the water that SurfaceTexture was last written from. 0 before the first time. */
    uint64 SurfaceRevision = 0;

    /** The ground revision of the water that OtherHeightsTexture was written from. */
    uint64 OtherHeightsRevision = 0;

    /**
     * How many draw the lower surfaces. More than one e.g. while a level replaces another one:
     * the component of the new level can begin before that of the old one ends.
     */
    int32 LowerSurfaceDrawerCount = 0;
};
