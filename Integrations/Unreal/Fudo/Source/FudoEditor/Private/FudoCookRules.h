// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ICookInfo.h"

/** What Fudo adds to the cook, besides what the cooked assets refer to. */
namespace FudoCookRules
{
/**
 * Adds the materials table of the project settings (UFudoSettings) to the cook.
 * The cook follows references from assets but not from settings, so the table would otherwise be left out of a packaged game.
 * Nothing is added if no table is set. The game logs that when it begins play.
 *
 * Called by UE::Cook::FDelegates::ModifyCook.
 */
void AddPackages(UE::Cook::ICookInfo& cookInfo, TArray<UE::Cook::FPackageCookRule>& rules);
} // namespace FudoCookRules
