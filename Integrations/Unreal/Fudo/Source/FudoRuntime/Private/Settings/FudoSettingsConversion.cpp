// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "Settings/FudoSettingsConversion.h"

#include "Engine/DataTable.h"
#include "FudoLog.h"
#include "Grid/FudoConversion.h"
#include "Settings/FudoMaterialRow.h"
#include "Settings/FudoSettings.h"

namespace FudoSettingsConversion
{
UDataTable* LoadMaterialsTable(const UFudoSettings& settings)
{
    if (settings.MaterialsTable.IsNull())
    {
        UE_LOG(LogFudo, Error, TEXT("Set the materials table in Project Settings > Plugins > Fudo"));
        return nullptr;
    }
    UDataTable* table = settings.MaterialsTable.LoadSynchronous();
    if (table == nullptr)
    {
        // The usual cause in a packaged build: the table was not cooked, e.g. because the plugin's editor module was not loaded
        UE_LOG(LogFudo,
            Error,
            TEXT("Could not load the materials table %s. In a packaged build, check that it was cooked: "
                 "the FudoEditor module of the Fudo plugin adds it to the cook"),
            *settings.MaterialsTable.ToString());
    }
    return table;
}

bool ConvertMaterials(const UDataTable& table, FConvertedMaterials& out)
{
    if (table.GetRowStruct() == nullptr || !table.GetRowStruct()->IsChildOf(FFudoMaterialRow::StaticStruct()))
    {
        UE_LOG(LogFudo, Error, TEXT("The materials table %s does not have FudoMaterialRow rows"), *table.GetPathName());
        return false;
    }

    // The rows are collected first, so a bad row can stop the conversion (ForeachRow cannot stop partway)
    TArray<TPair<FName, const FFudoMaterialRow*>> rows;
    table.ForeachRow<FFudoMaterialRow>(
        TEXT("ConvertMaterials"), [&rows](const FName& name, const FFudoMaterialRow& row) { rows.Emplace(name, &row); });

    // Every name is stored before any MaterialDef points to one, so adding names never moves a string that is pointed to
    out.Names.reserve(rows.Num());
    for (const TPair<FName, const FFudoMaterialRow*>& row : rows)
    {
        out.Names.emplace_back(TCHAR_TO_UTF8(*row.Key.ToString()));
    }

    bool hasEmptyMaterial = false;
    int32 index = 0;
    for (const TPair<FName, const FFudoMaterialRow*>& row : rows)
    {
        const FFudoMaterialRow& material = *row.Value;
        const TOptional<fudo::core::MaterialId> id = FudoConversion::ToFudoMaterialId(material.Id);
        if (!id.IsSet())
        {
            UE_LOG(
                LogFudo, Error, TEXT("The material %s has the ID %d, outside 0 to %d"), *row.Key.ToString(), material.Id, fudo::core::MaxMaterialId);
            return false;
        }
        const fudo::core::MaterialDef def{ *id, out.Names[index].c_str(), material.bIsSolid };
        ++index;

        if (def.Id != fudo::core::EmptyMaterialId)
        {
            out.Materials.push_back(def);
            continue;
        }
        if (hasEmptyMaterial)
        {
            UE_LOG(LogFudo, Error, TEXT("The material %s has the ID 0, which another row already has"), *row.Key.ToString());
            return false;
        }
        out.EmptyMaterial = def;
        hasEmptyMaterial = true;
    }
    if (!hasEmptyMaterial)
    {
        UE_LOG(LogFudo, Error, TEXT("The materials table %s needs a row with the ID 0 (the empty material)"), *table.GetPathName());
        return false;
    }
    return true;
}

fudo::terrain::TerrainDesc MakeTerrainDesc(const UFudoSettings& settings)
{
    fudo::terrain::TerrainDesc desc;
    desc.Space.CellSize = settings.TerrainCellSize;
    desc.Space.ChunkShift = settings.TerrainChunkShift;
    desc.MaxTrackedChunks = settings.TerrainMaxTrackedChunks;
    return desc;
}
} // namespace FudoSettingsConversion
