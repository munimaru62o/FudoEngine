// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Views/FudoDebugArrows.h"

namespace
{
// The colors, by the speed as a share of the reference speed: SlowColor at 0, ReferenceColor at 1, FastColor at FastShare and above

const FLinearColor SlowColor(0.0f, 0.8f, 1.0f);
const FLinearColor ReferenceColor(1.0f, 1.0f, 1.0f);
const FLinearColor FastColor(1.0f, 0.1f, 0.05f);
constexpr double FastShare = 2.0;

/** The speed that the longest arrow stands for, as a share of the reference speed. Faster ones are drawn as long. */
constexpr double FullLengthShare = 2.0;

// The longest and the shortest arrow, as a share of MaxLength. The longest leaves a gap, so arrows next to each other do not touch.
// The shortest keeps slow ones visible.

constexpr double MaxLengthShare = 0.8;
constexpr double MinLengthShare = 0.15;

/** The length of the two lines of the head, as a share of the arrow. */
constexpr double HeadShare = 0.25;

/** The reference speed used when the given one is below MinVisibleSpeed (cm/s). */
constexpr double DefaultReferenceSpeed = 100.0;

/** 0 draws lines one pixel wide at any distance. */
constexpr float LineThickness = 0.0f;

/** The color of a speed, as a share of the reference speed. */
FLinearColor GetSpeedColor(double speedShare)
{
    if (speedShare <= 1.0)
    {
        return FLinearColor::LerpUsingHSV(SlowColor, ReferenceColor, static_cast<float>(speedShare));
    }
    return FLinearColor::LerpUsingHSV(ReferenceColor, FastColor, static_cast<float>(FMath::Min((speedShare - 1.0) / (FastShare - 1.0), 1.0)));
}
} // namespace

FFudoDebugArrows::FFudoDebugArrows(double maxLength, double referenceSpeed)
    : MaxLength(maxLength)
    , ReferenceSpeed(referenceSpeed >= MinVisibleSpeed ? referenceSpeed : DefaultReferenceSpeed)
{
}

void FFudoDebugArrows::Add(const FVector& location, const FVector& velocity, ESceneDepthPriorityGroup depthPriority)
{
    const double speed = velocity.Length();
    if (speed < MinVisibleSpeed)
    {
        return;
    }
    const double speedShare = speed / ReferenceSpeed;
    const FLinearColor color = GetSpeedColor(speedShare);
    const double length = MaxLength * FMath::Clamp(speedShare / FullLengthShare * MaxLengthShare, MinLengthShare, MaxLengthShare);
    const FVector direction = velocity / speed;
    const FVector tail = location - direction * (length / 2.0);
    const FVector tip = location + direction * (length / 2.0);
    // The head lies in a plane with the direction and a side across it, which is horizontal unless the velocity is vertical
    FVector side = FVector::CrossProduct(direction, FVector::UpVector);
    if (!side.Normalize())
    {
        side = FVector::ForwardVector;
    }
    const FVector headBase = tip - direction * (length * HeadShare);
    const FVector headSide = side * (length * HeadShare / 2.0);
    Lines.Emplace(tail, tip, color, 0.0f, LineThickness, depthPriority);
    Lines.Emplace(tip, headBase + headSide, color, 0.0f, LineThickness, depthPriority);
    Lines.Emplace(tip, headBase - headSide, color, 0.0f, LineThickness, depthPriority);
}

void FFudoDebugArrows::Draw(ULineBatchComponent& lines)
{
    lines.Flush();
    lines.DrawLines(Lines);
}
