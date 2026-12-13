// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include "fudo/core/Material.h"

#include <cstddef>

namespace fudo::core
{
    Result<MaterialRegistry> MaterialRegistry::Create(const MaterialDef& emptyMaterial)
    {
        if (emptyMaterial.Name == nullptr)
        {
            return MakeError(ErrorCode::InvalidArgument, "MaterialDef::Name must not be null");
        }
        if (emptyMaterial.Id != EmptyMaterialId)
        {
            return MakeError(ErrorCode::InvalidArgument, "the empty material must have MaterialDef::Id 0");
        }

        MaterialRegistry registry;
        registry.Store(emptyMaterial);
        return registry;
    }

    ValidationResult MaterialRegistry::Register(const MaterialDef& def)
    {
        if (def.Name == nullptr)
        {
            return MakeError(ErrorCode::InvalidArgument, "MaterialDef::Name must not be null");
        }
        if (def.Id == EmptyMaterialId)
        {
            return MakeError(ErrorCode::InvalidArgument, "MaterialDef::Id 0 is the empty material, which is given to Create");
        }
        if (IsRegistered(def.Id))
        {
            return MakeError(ErrorCode::AlreadyExists, "a material with this MaterialDef::Id is already registered");
        }

        Store(def);
        return MakeSuccess();
    }

    void MaterialRegistry::Store(const MaterialDef& def)
    {
        const std::size_t index = def.Id;
        if (index >= Entries.size())
        {
            Entries.resize(index + 1);   // The new entries stay unregistered
        }
        Entry& entry = Entries[index];
        entry.Def = def;
        entry.Def.Name = nullptr;
        entry.Name = def.Name;
        entry.IsRegistered = true;
    }
}
