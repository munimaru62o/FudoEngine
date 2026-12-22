// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>

#include "Fakes/AssertSpy.h"
#include "fudo/core/base/Result.h"
#include "fudo/core/material/Material.h"

using fudo::core::EmptyMaterialId;
using fudo::core::ErrorCode;
using fudo::core::MaterialDef;
using fudo::core::MaterialId;
using fudo::core::MaterialRegistry;
using fudo::core::Result;
using fudo::core::ValidationResult;

namespace
{
constexpr MaterialId RockId = 1;
constexpr MaterialId SandId = 5;

const MaterialDef Air{ EmptyMaterialId, "Air", false };

MaterialRegistry MakeRegistry()
{
    Result<MaterialRegistry> result = MaterialRegistry::Create(Air);
    REQUIRE(result.HasValue());
    return std::move(result).GetValue();
}

void CheckRejected(MaterialRegistry& registry, const MaterialDef& def, ErrorCode expected)
{
    const ValidationResult result = registry.Register(def);
    REQUIRE(result.HasError());
    CHECK(result.GetError().Code == expected);
}
} // namespace

TEST_CASE("A new registry has only the empty material", "[core][material]")
{
    const MaterialRegistry registry = MakeRegistry();
    REQUIRE(registry.IsRegistered(EmptyMaterialId));
    CHECK(std::string(registry.Get(EmptyMaterialId).Name) == "Air");
    CHECK(registry.Get(EmptyMaterialId).Id == EmptyMaterialId);
    CHECK_FALSE(registry.Get(EmptyMaterialId).IsSolid);
    CHECK_FALSE(registry.IsRegistered(RockId));
}

TEST_CASE("The host decides the empty material", "[core][material]")
{
    // e.g. a game set in space, or one where unfilled cells are solid
    Result<MaterialRegistry> result = MaterialRegistry::Create(MaterialDef{ EmptyMaterialId, "Vacuum", true });
    REQUIRE(result.HasValue());
    CHECK(std::string(result->Get(EmptyMaterialId).Name) == "Vacuum");
    CHECK(result->Get(EmptyMaterialId).IsSolid);
}

TEST_CASE("An invalid empty material is rejected", "[core][material]")
{
    SECTION("A null name")
    {
        const Result<MaterialRegistry> result = MaterialRegistry::Create(MaterialDef{ EmptyMaterialId, nullptr, false });
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    }

    SECTION("An ID other than EmptyMaterialId")
    {
        const Result<MaterialRegistry> result = MaterialRegistry::Create(MaterialDef{ RockId, "Rock", false });
        REQUIRE(result.HasError());
        CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    }
}

TEST_CASE("Registered materials are found by their ID", "[core][material]")
{
    MaterialRegistry registry = MakeRegistry();
    REQUIRE(registry.Register(MaterialDef{ SandId, "Sand", true }).IsSuccess());
    REQUIRE(registry.Register(MaterialDef{ RockId, "Rock", true }).IsSuccess());

    const MaterialDef rock = registry.Get(RockId);
    CHECK(rock.Id == RockId);
    CHECK(std::string(rock.Name) == "Rock");
    CHECK(rock.IsSolid);
    CHECK(std::string(registry.Get(SandId).Name) == "Sand");

    // IDs between registered ones stay unregistered
    for (MaterialId id = RockId + 1; id < SandId; ++id)
    {
        CHECK_FALSE(registry.IsRegistered(id));
    }
}

TEST_CASE("The largest ID can be registered", "[core][material]")
{
    STATIC_REQUIRE(fudo::core::MaxMaterialId == std::numeric_limits<MaterialId>::max());
    MaterialRegistry registry = MakeRegistry();
    REQUIRE(registry.Register(MaterialDef{ fudo::core::MaxMaterialId, "Largest", false }).IsSuccess());
    CHECK(registry.IsRegistered(fudo::core::MaxMaterialId));
    CHECK(std::string(registry.Get(fudo::core::MaxMaterialId).Name) == "Largest");
}

TEST_CASE("The registry keeps its own copy of the names", "[core][material]")
{
    MaterialRegistry registry = MakeRegistry();
    char name[] = "Rock";
    REQUIRE(registry.Register(MaterialDef{ RockId, name, true }).IsSuccess());
    name[0] = 'X';
    CHECK(std::string(registry.Get(RockId).Name) == "Rock");
}

TEST_CASE("Invalid materials are rejected", "[core][material]")
{
    MaterialRegistry registry = MakeRegistry();
    REQUIRE(registry.Register(MaterialDef{ RockId, "Rock", true }).IsSuccess());

    SECTION("A null name")
    {
        CheckRejected(registry, MaterialDef{ SandId, nullptr, true }, ErrorCode::InvalidArgument);
        CHECK_FALSE(registry.IsRegistered(SandId));
    }

    SECTION("The ID of the empty material")
    {
        CheckRejected(registry, MaterialDef{ EmptyMaterialId, "NotAir", true }, ErrorCode::InvalidArgument);
        CHECK(std::string(registry.Get(EmptyMaterialId).Name) == "Air");
        CHECK_FALSE(registry.Get(EmptyMaterialId).IsSolid);
    }

    SECTION("An ID that is already registered keeps the first material")
    {
        CheckRejected(registry, MaterialDef{ RockId, "Other", false }, ErrorCode::AlreadyExists);
        CHECK(std::string(registry.Get(RockId).Name) == "Rock");
        CHECK(registry.Get(RockId).IsSolid);
    }
}

TEST_CASE("A registry can be copied and moved", "[core][material]")
{
    static_assert(std::is_nothrow_move_constructible_v<MaterialRegistry>);
    static_assert(std::is_nothrow_move_assignable_v<MaterialRegistry>);
    static_assert(!std::is_default_constructible_v<MaterialRegistry>, "A registry is made by Create");

    MaterialRegistry source = MakeRegistry();
    REQUIRE(source.Register(MaterialDef{ RockId, "Rock", true }).IsSuccess());

    SECTION("A copy is independent of the source")
    {
        MaterialRegistry copy(source);
        REQUIRE(copy.Register(MaterialDef{ SandId, "Sand", true }).IsSuccess());
        CHECK(std::string(copy.Get(RockId).Name) == "Rock");
        CHECK(copy.IsRegistered(SandId));
        CHECK_FALSE(source.IsRegistered(SandId));
        CHECK(std::string(source.Get(RockId).Name) == "Rock");
    }

    SECTION("Moving keeps the materials")
    {
        MaterialRegistry moved(std::move(source));
        CHECK(std::string(moved.Get(RockId).Name) == "Rock");

        MaterialRegistry assigned = MakeRegistry();
        assigned = std::move(moved);
        CHECK(std::string(assigned.Get(RockId).Name) == "Rock");
        CHECK(assigned.Get(RockId).IsSolid);
        CHECK(std::string(assigned.Get(EmptyMaterialId).Name) == "Air");
    }
}

#if FUDO_ENABLE_ASSERTS

TEST_CASE("Getting an unregistered material is caught by FUDO_ASSERT, and returns the empty material", "[core][material]")
{
    const fudo::tests::ScopedAssertSpy spy;
    const MaterialRegistry registry = MakeRegistry();

    const MaterialDef def = registry.Get(RockId);
    CHECK(spy.GetFailureCount() == 1);
    CHECK(def.Id == EmptyMaterialId);
    CHECK(std::string(def.Name) == "Air");
}

#endif
