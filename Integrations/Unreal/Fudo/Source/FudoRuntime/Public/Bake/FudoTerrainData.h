// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"

#include "FudoTerrainData.generated.h"

/**
 * @struct FFudoCaptureAreaDesc
 * @brief What an AFudoCaptureArea of a level captures: its box and its material.
 */
USTRUCT()
struct FUDORUNTIME_API FFudoCaptureAreaDesc
{
    GENERATED_BODY()

    /** The name of the actor, for the log. Not compared by UFudoTerrainData::HasSameCaptureAreas. */
    UPROPERTY(VisibleAnywhere, Category = "Fudo")
    FString Name;

    /** The box in the world (cm), as if it were not rotated. */
    UPROPERTY(VisibleAnywhere, Category = "Fudo")
    FBox Box = FBox(ForceInit);

    /** An ID in the materials table. */
    UPROPERTY(VisibleAnywhere, Category = "Fudo")
    int32 MaterialId = 0;
};

/**
 * @class UFudoTerrainData
 * @brief The terrain of a level, baked in the editor, so the game does not capture the level when it begins play.
 *
 * Made with the Bake button of AFudoBakedTerrain, which also creates the asset.
 * It keeps the capture areas it was baked from, so the game can tell when they were moved or changed since:
 * it then captures the level as if there were no bake, and logs a warning.
 *
 * @note Only the capture areas are compared. After moving or changing what is in them (e.g. a mesh), bake again.
 */
UCLASS()
class FUDORUNTIME_API UFudoTerrainData : public UObject
{
    GENERATED_BODY()

  public:
    virtual void Serialize(FArchive& Ar) override;

    /** The cells, as written by fudo::terrain::Serialize. Empty until it is baked. */
    TConstArrayView<uint8> GetBytes() const { return Bytes; }

    /** Whether the capture areas are the ones this was baked from, in any order. Areas with the same box and material count as the same. */
    bool HasSameCaptureAreas(TConstArrayView<FFudoCaptureAreaDesc> areas) const;

#if WITH_EDITOR
    /**
     * Captures the level with the project settings, and replaces the data with it. Logs why and returns false if it fails,
     * and the data is not changed then. It fails if any capture area cannot be captured (e.g. its material is not registered),
     * so a bake always has every area.
     *
     * @note In a level with World Partition, only what is loaded is captured.
     */
    bool Bake(const UWorld& level);
#endif

  private:
    /**
     * The cells, as written by fudo::terrain::Serialize.
     * Stored by Serialize as one block instead of as a property, which would store each of the millions of bytes on its own.
     */
    TArray<uint8> Bytes;

    /** The capture areas of the level when it was baked. */
    UPROPERTY(VisibleAnywhere, Category = "Fudo")
    TArray<FFudoCaptureAreaDesc> CaptureAreas;

    /** When it was baked (UTC). */
    UPROPERTY(VisibleAnywhere, Category = "Fudo")
    FDateTime BakeTime;
};
