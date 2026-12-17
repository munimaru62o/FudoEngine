// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <catch2/catch_tostring.hpp>

#include <sstream>
#include <string>

#include "fudo/core/space/Coord.h"

namespace Catch
{
// Lets Catch2 print the core coordinate types in failure messages (instead of "{?}")

template <>
struct StringMaker<fudo::core::WorldPos>
{
    static std::string convert(const fudo::core::WorldPos& value)
    {
        std::ostringstream stream;
        stream << "WorldPos{ " << value.X << ", " << value.Y << ", " << value.Z << " }";
        return stream.str();
    }
};

template <>
struct StringMaker<fudo::core::CellCoord>
{
    static std::string convert(const fudo::core::CellCoord& value)
    {
        std::ostringstream stream;
        stream << "CellCoord{ " << value.X << ", " << value.Y << ", " << value.Z << " }";
        return stream.str();
    }
};

template <>
struct StringMaker<fudo::core::ChunkCoord>
{
    static std::string convert(const fudo::core::ChunkCoord& value)
    {
        std::ostringstream stream;
        stream << "ChunkCoord{ " << value.X << ", " << value.Y << ", " << value.Z << " }";
        return stream.str();
    }
};

template <>
struct StringMaker<fudo::core::ColumnCoord>
{
    static std::string convert(const fudo::core::ColumnCoord& value)
    {
        std::ostringstream stream;
        stream << "ColumnCoord{ " << value.X << ", " << value.Y << " }";
        return stream.str();
    }
};

template <>
struct StringMaker<fudo::core::ColumnChunkCoord>
{
    static std::string convert(const fudo::core::ColumnChunkCoord& value)
    {
        std::ostringstream stream;
        stream << "ColumnChunkCoord{ " << value.X << ", " << value.Y << " }";
        return stream.str();
    }
};
} // namespace Catch
