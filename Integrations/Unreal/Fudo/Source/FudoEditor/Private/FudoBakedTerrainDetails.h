// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

/**
 * @class FFudoBakedTerrainDetails
 * @brief Adds the Bake button to the details of an AFudoBakedTerrain.
 *
 * The button captures the level into the asset of the actor, and creates the asset next to the level if the actor has none.
 * The level and the asset are left unsaved, like after building the lighting.
 */
class FFudoBakedTerrainDetails : public IDetailCustomization
{
  public:
    static TSharedRef<IDetailCustomization> MakeInstance();

  public:
    virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
};
