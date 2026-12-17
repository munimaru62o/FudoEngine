// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "fudo/core/base/Result.h"

using fudo::core::ErrorCode;
using fudo::core::MakeError;
using fudo::core::MakeSuccess;
using fudo::core::Result;
using fudo::core::ValidationResult;

namespace
{
/**
 * @struct Tracked
 * @brief Counts live instances, to check that Result constructs and destroys its value exactly once.
 */
struct Tracked
{
    static inline int Alive = 0;

    explicit Tracked(int value)
        : Value(value)
    {
        ++Alive;
    }
    Tracked(const Tracked& other)
        : Value(other.Value)
    {
        ++Alive;
    }
    Tracked(Tracked&& other) noexcept
        : Value(other.Value)
    {
        ++Alive;
    }
    ~Tracked() { --Alive; }

    Tracked& operator=(const Tracked&) = default;
    Tracked& operator=(Tracked&&) = default;

    int Value;
};

/** The usual shape of a function that can fail. */
Result<int> ParsePositive(int input)
{
    if (input <= 0)
    {
        return MakeError(ErrorCode::InvalidArgument, "input must be positive");
    }
    return input;
}

ValidationResult CheckPowerOfTwo(int value)
{
    if (value <= 0 || (value & (value - 1)) != 0)
    {
        return MakeError(ErrorCode::InvalidArgument, "value must be a power of two");
    }
    return MakeSuccess();
}
} // namespace

TEST_CASE("A Result holding a value", "[core][result]")
{
    const Result<int> result = ParsePositive(42);

    CHECK(result.HasValue());
    CHECK_FALSE(result.HasError());
    CHECK(static_cast<bool>(result));
    CHECK(result.GetValue() == 42);
    CHECK(*result == 42);
    CHECK(result.ValueOr(0) == 42);
}

TEST_CASE("A Result holding an error", "[core][result]")
{
    const Result<int> result = ParsePositive(-1);

    CHECK_FALSE(result.HasValue());
    CHECK(result.HasError());
    CHECK_FALSE(static_cast<bool>(result));
    CHECK(result.GetError().Code == ErrorCode::InvalidArgument);
    CHECK(std::string_view(result.GetError().Message) == "input must be positive");
    CHECK(result.ValueOr(7) == 7);
}

TEST_CASE("Result converts from values like std::expected", "[core][result]")
{
    // const char* converts implicitly to std::string
    Result<std::string> text = "abc";
    REQUIRE(text.HasValue());
    CHECK(text->size() == 3);

    text.GetValue() += "def";
    CHECK(*text == "abcdef");
}

TEST_CASE("Result works with move-only types", "[core][result]")
{
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<Result<std::unique_ptr<int>>>);
    STATIC_REQUIRE(std::is_move_constructible_v<Result<std::unique_ptr<int>>>);

    Result<std::unique_ptr<int>> result = std::make_unique<int>(5);
    REQUIRE(result.HasValue());

    const std::unique_ptr<int> taken = std::move(result).GetValue();
    REQUIRE(taken != nullptr);
    CHECK(*taken == 5);
}

TEST_CASE("Result constructs and destroys its value exactly once", "[core][result]")
{
    Tracked::Alive = 0;
    {
        Result<Tracked> a = Tracked(1);
        CHECK(Tracked::Alive == 1);

        Result<Tracked> b = a; // copy of a value
        CHECK(Tracked::Alive == 2);

        Result<Tracked> e = MakeError(ErrorCode::OutOfRange, "error");
        CHECK(Tracked::Alive == 2);

        e = a; // error <- value
        CHECK(Tracked::Alive == 3);
        CHECK(e->Value == 1);

        a = MakeError(ErrorCode::OutOfRange, "error"); // value <- error
        CHECK(Tracked::Alive == 2);
        CHECK_FALSE(a.HasValue());

        b = std::move(e); // value <- value (e still holds its moved-from value)
        CHECK(Tracked::Alive == 2);

        const Result<Tracked>& alias = b;
        b = alias; // self-assignment keeps the value
        CHECK(Tracked::Alive == 2);
        CHECK(b->Value == 1);
    }
    CHECK(Tracked::Alive == 0);
}

TEST_CASE("Result moves without throwing", "[core][result]")
{
    // Result<T> requires a T whose move constructor does not throw (a static_assert in Result),
    // so that an assignment can never leave it with neither a value nor an error.
    // A Result of such a T is itself nothrow movable.
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<Result<int>>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<Result<std::string>>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<Result<std::unique_ptr<int>>>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<Result<Tracked>>);
}

TEST_CASE("A Result is never taken as the value of another Result", "[core][result]")
{
    // Result<bool> must not be constructible from a Result of another type:
    // through Result's explicit operator bool, an error would become a successful false.
    STATIC_REQUIRE_FALSE(std::is_constructible_v<Result<bool>, Result<int>&>);
    STATIC_REQUIRE_FALSE(std::is_constructible_v<Result<bool>, const Result<int>&>);
    STATIC_REQUIRE_FALSE(std::is_constructible_v<Result<bool>, Result<int>&&>);
    STATIC_REQUIRE_FALSE(std::is_constructible_v<Result<bool>, ValidationResult&>);

    // Ordinary bool values and same-type copies still work
    STATIC_REQUIRE(std::is_constructible_v<Result<bool>, bool>);
    STATIC_REQUIRE(std::is_copy_constructible_v<Result<bool>>);

    const Result<bool> falseValue = false;
    REQUIRE(falseValue.HasValue());
    CHECK_FALSE(falseValue.GetValue());

    const Result<bool> copied(falseValue);
    REQUIRE(copied.HasValue());
    CHECK_FALSE(copied.GetValue());

    const Result<bool> error = MakeError(ErrorCode::OutOfRange, "error");
    const Result<bool> copiedError(error);
    REQUIRE_FALSE(copiedError.HasValue());
    CHECK(copiedError.GetError().Code == ErrorCode::OutOfRange);
}

TEST_CASE("ValidationResult is a success or an error", "[core][result]")
{
    const ValidationResult ok = CheckPowerOfTwo(16);
    CHECK(ok.IsSuccess());
    CHECK_FALSE(ok.HasError());
    CHECK(static_cast<bool>(ok));
    CHECK(ok.HasValue()); // The same as IsSuccess(), under the name Result<T> uses

    const ValidationResult ng = CheckPowerOfTwo(12);
    CHECK_FALSE(ng.IsSuccess());
    CHECK_FALSE(static_cast<bool>(ng));
    CHECK_FALSE(ng.HasValue());
    REQUIRE(ng.HasError());
    CHECK(ng.GetError().Code == ErrorCode::InvalidArgument);
}

TEST_CASE("MakeSuccess creates a successful ValidationResult", "[core][result]")
{
    const ValidationResult result = MakeSuccess();
    CHECK(result.IsSuccess());
    CHECK_FALSE(result.HasError());
}

TEST_CASE("ToString gives the ErrorCode name", "[core][result]")
{
    CHECK(std::string_view(ToString(ErrorCode::InvalidArgument)) == "InvalidArgument");
    CHECK(std::string_view(ToString(ErrorCode::OutOfRange)) == "OutOfRange");
    CHECK(std::string_view(ToString(ErrorCode::AlreadyExists)) == "AlreadyExists");
    CHECK(std::string_view(ToString(ErrorCode::InvalidData)) == "InvalidData");
}
