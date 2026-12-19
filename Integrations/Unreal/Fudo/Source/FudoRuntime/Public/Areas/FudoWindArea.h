// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Areas/FudoArea.h"
#include "CoreMinimal.h"

#include "FudoWindArea.generated.h"

/**
 * @class AFudoWindArea
 * @brief Where the Fudo world of a level has wind. A level without one has no wind.
 *
 * Place one in a level, then move and scale its box in the viewport.
 * - The area is every wind chunk with a cell whose center is inside the box, so it can reach past the box by up to one chunk.
 * - The cells at the sides of the area hold the ambient wind, and the wind right next to them is less real,
 *   so make the box a little larger than the place to watch.
 * - The terrain inside it blocks the wind.
 *
 * Every cell of the area is calculated every UFudoSettings::WindStepSeconds, so make it only as large as needed.
 *
 * @note A level with more than one, or with one that cannot be used (e.g. thinner than a cell, too large, or with the wind settings
 *       not valid), logs an error and has no wind. The rest of the Fudo world (e.g. the terrain) still works.
 */
UCLASS()
class FUDORUNTIME_API AFudoWindArea : public AFudoArea
{
    GENERATED_BODY()

  public:
    AFudoWindArea();

  public:
    FVector GetAmbientWind() const { return AmbientWind; }

  private:
    /**
     * The wind that blows into the area from its sides when play begins (cm/s), until UFudoWind::EnqueueSetAmbientWind changes it.
     * Each component within 100000 cm/s.
     */
    UPROPERTY(EditAnywhere, Category = "Fudo", meta = (Units = "CentimetersPerSecond"))
    FVector AmbientWind = FVector(500.0, 0.0, 0.0);
};
