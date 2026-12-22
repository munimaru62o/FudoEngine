// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <catch2/catch_tostring.hpp>

#include <sstream>
#include <string>

#include "fudo/terrain/Terrain.h"
#include "fudo/terrain/TerrainCell.h"

namespace Catch
{
// Lets Catch2 print the terrain types in failure messages (instead of "{?}")

template <>
struct StringMaker<fudo::terrain::TerrainCell>
{
    static std::string convert(const fudo::terrain::TerrainCell& value)
    {
        std::ostringstream stream;
        // As numbers, since uint8_t would be printed as a character
        stream << "TerrainCell{ " << static_cast<int>(value.Material) << ", " << static_cast<int>(value.Fill) << " }";
        return stream.str();
    }
};

template <>
struct StringMaker<fudo::terrain::TerrainGap>
{
    static std::string convert(const fudo::terrain::TerrainGap& value)
    {
        std::ostringstream stream;
        stream << "TerrainGap{ " << value.Floor << ", " << value.Ceiling << " }";
        return stream.str();
    }
};
} // namespace Catch
