// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "Components/LineBatchComponent.h"
#include "CoreMinimal.h"

/**
 * @class FFudoDebugArrows
 * @brief Collects arrows of thin lines that show which way something moves and how fast (e.g. the wind, or the flow of the water),
 *        then draws them all at once with a line batch component.
 *
 * - An arrow is centered on its location and points along its velocity.
 * - Its length grows with the speed, from MinLengthShare to MaxLengthShare of MaxLength,
 *   which it reaches at twice the reference speed.
 * - Its color blends with the speed compared with the reference speed:
 *   cyan at 0, white at the reference speed, and red at twice it and faster.
 * - A velocity slower than MinVisibleSpeed has no arrow.
 * - The arrows are hidden behind meshes, like the rest of the world.
 *
 * Usage:
 * @code
 * FFudoDebugArrows arrows(cellSize, ambientSpeed);   // cm, cm/s
 * for (...)
 * {
 *     arrows.Add(cellCenter, velocity);   // cm, cm/s
 * }
 * arrows.Draw(*Lines);   // Replaces what Lines drew before
 * @endcode
 */
class FFudoDebugArrows
{
  public:
    /** Slower velocities have no arrow (cm/s). */
    static constexpr double MinVisibleSpeed = 1.0;

  public:
    /**
     * @param maxLength      The length of the longest arrow (cm), e.g. the size of a cell, so neighboring arrows do not touch.
     * @param referenceSpeed The speed drawn white at half the longest length (cm/s), e.g. the ambient wind.
     *                       A speed below MinVisibleSpeed is replaced by a default, so the arrows still have colors and lengths.
     */
    FFudoDebugArrows(double maxLength, double referenceSpeed);

  public:
    /** Adds an arrow at a location (cm) for a velocity (cm/s). */
    void Add(const FVector& location, const FVector& velocity);

    /** Removes what lines drew before, then draws the arrows added since this was made. */
    void Draw(ULineBatchComponent& lines);

  private:
    double MaxLength;
    double ReferenceSpeed;
    TArray<FBatchedLine> Lines;
};
