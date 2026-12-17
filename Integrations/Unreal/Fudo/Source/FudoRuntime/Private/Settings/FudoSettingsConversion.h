// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include "CoreMinimal.h"

#include <string>
#include <vector>

#include "fudo/core/material/Material.h"
#include "fudo/terrain/Terrain.h"

class UDataTable;
class UFudoSettings;

/**
 * @struct FConvertedMaterials
 * @brief The materials of a DataTable, converted for the core.
 *
 * Each MaterialDef's Name points into Names, so the two are kept together until the world is created.
 */
struct FConvertedMaterials
{
    fudo::core::MaterialDef EmptyMaterial;
    std::vector<fudo::core::MaterialDef> Materials;
    std::vector<std::string> Names;
};

/** Turns the project settings (UFudoSettings) into the descs of the core, for the game and for baking in the editor. */
namespace FudoSettingsConversion
{
/** Loads the materials table of the project settings. Logs why and returns null if it cannot be loaded. */
UDataTable* LoadMaterialsTable(const UFudoSettings& settings);

/** Converts the rows of a materials table. Logs why and returns false if a row cannot be converted. */
bool ConvertMaterials(const UDataTable& table, FConvertedMaterials& out);

/** Makes the desc of the terrain from the project settings. World::Create checks the values. */
fudo::terrain::TerrainDesc MakeTerrainDesc(const UFudoSettings& settings);
} // namespace FudoSettingsConversion
