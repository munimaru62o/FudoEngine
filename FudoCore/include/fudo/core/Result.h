// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

#include "fudo/core/Api.h"
#include "fudo/core/Assert.h"

// Return values for failures the caller is expected to handle (invalid settings, edits out of range, duplicate IDs, ...). 
// Bugs in the code use FUDO_ASSERT instead.
//
// Result<T> follows the semantics of C++23 std::expected<T, Error> (construction from a value or from MakeError(), operator bool / * / ->),
// with names in the core's naming style (HasValue / HasError / GetValue / GetError / ValueOr).
// ValidationResult (Result<void>) is a success or an error: create a success with MakeSuccess(), and check it with IsSuccess().

namespace fudo::core
{
    // What kind of failure. Values are only added when a concrete use needs them.
    enum class ErrorCode : uint32_t
    {
        InvalidArgument = 1,   // A setting or argument breaks a rule (e.g. a cell size that is not a power of two)
        OutOfRange,            // A position or index outside the valid range
        AlreadyExists,         // A duplicate ID or name
    };

    // The enumerator name, for logs and test output
    [[nodiscard]] FUDO_CORE_API const char* ToString(ErrorCode code);

    struct Error
    {
        ErrorCode   Code;
        const char* Message;   // Must point to a string literal (static storage). Never freed.
    };

    // An error being returned. Corresponds to std::unexpected<Error>; create it with MakeError().
    struct Unexpected
    {
        Error Value;
    };

    [[nodiscard]] constexpr Unexpected MakeError(ErrorCode code, const char* message)
    {
        return Unexpected{ Error{ code, message } };
    }

    template <class T>
    class Result;

    namespace detail
    {
        // True for every Result<X>
        template <class T>
        inline constexpr bool IsResult = false;

        template <class T>
        inline constexpr bool IsResult<Result<T>> = true;
    }

    // Holds either a T or an Error.
    //   Result<int> Parse(...) { if (...) return MakeError(ErrorCode::InvalidArgument, "..."); return 42; }
    // Accessing the value of an error result (or the error of a value result) is a bug and is caught by FUDO_ASSERT.
    //
    // The content is a std::variant<T, Error>, so no T is constructed for an error result,
    // and T does not need a default constructor.
    // Copy, move, assignment and destruction are the variant's (available when T supports them).
    //
    // T's move constructor must not throw (checked below).
    // The header is also compiled in targets with exceptions enabled (tests, hosts),
    // and there a throwing move during an assignment (an error result <- a value result) could leave the variant
    // with neither a value nor an error (valueless_by_exception).
    // With a non-throwing move this cannot happen:
    // move assignment constructs T without throwing,
    // and copy assignment copies into a temporary first and then moves it in.
    // A defaulted or implicitly declared move constructor is noexcept when all members' moves are,
    // so this usually needs no extra work. A hand-written move constructor must be declared noexcept.
    template <class T>
    class [[nodiscard]] Result
    {
        static_assert(!std::is_reference_v<T>, "Result<T&> is not supported");
        static_assert(!std::is_same_v<std::remove_cv_t<T>, Error>, "Result<Error> is not supported");
        static_assert(!std::is_same_v<std::remove_cv_t<T>, Unexpected>, "Result<Unexpected> is not supported");
        static_assert(std::is_nothrow_move_constructible_v<T>, "Result<T> requires a T whose move constructor does not throw (declare it noexcept)");

    public:
        using ValueType = T;

        // From a value (implicit when U converts to T implicitly, like std::expected).
        // No Result is accepted as a value, not even a Result of another type:
        // otherwise Result<bool> b(otherResult) would compile through Result's explicit operator bool,
        // turning an error into a successful false.
        // A same-type Result uses the copy / move constructors instead.
        template <class U = T>
            requires(std::is_constructible_v<T, U&&>
                && !detail::IsResult<std::remove_cvref_t<U>>
                && !std::is_same_v<std::remove_cvref_t<U>, Unexpected>)
        explicit(!std::is_convertible_v<U&&, T>) Result(U&& value)
            : Storage(std::in_place_index<ValueIndex>, std::forward<U>(value))
        {
        }

        // From an error: return MakeError(...);
        Result(const Unexpected& error)
            : Storage(std::in_place_index<ErrorIndex>, error.Value)
        {
        }

        [[nodiscard]] bool HasValue() const { return Storage.index() == ValueIndex; }
        [[nodiscard]] bool HasError() const { return Storage.index() == ErrorIndex; }
        explicit operator bool() const { return HasValue(); }

        [[nodiscard]] T& GetValue() &
        {
            T* value = std::get_if<ValueIndex>(&Storage);
            FUDO_ASSERT_MSG(value != nullptr, "Result::GetValue called on an error");
            return *value;
        }

        [[nodiscard]] const T& GetValue() const&
        {
            const T* value = std::get_if<ValueIndex>(&Storage);
            FUDO_ASSERT_MSG(value != nullptr, "Result::GetValue called on an error");
            return *value;
        }

        [[nodiscard]] T&& GetValue() &&
        {
            return std::move(GetValue());
        }

        [[nodiscard]] T& operator*() & { return GetValue(); }
        [[nodiscard]] const T& operator*() const& { return GetValue(); }
        [[nodiscard]] T&& operator*() && { return std::move(*this).GetValue(); }

        [[nodiscard]] T* operator->() { return std::addressof(GetValue()); }
        [[nodiscard]] const T* operator->() const { return std::addressof(GetValue()); }

        [[nodiscard]] const Error& GetError() const
        {
            const Error* error = std::get_if<ErrorIndex>(&Storage);
            FUDO_ASSERT_MSG(error != nullptr, "Result::GetError called on a value");
            return *error;
        }

        // The value, or fallback if this is an error
        template <class U>
        [[nodiscard]] T ValueOr(U&& fallback) const&
        {
            return HasValue() ? GetValue() : static_cast<T>(std::forward<U>(fallback));
        }

        template <class U>
        [[nodiscard]] T ValueOr(U&& fallback) &&
        {
            return HasValue() ? std::move(*this).GetValue() : static_cast<T>(std::forward<U>(fallback));
        }

    private:
        // The alternatives are selected by index, not by type,
        // so that a T that can be constructed from an Error is never confused with it.
        static constexpr std::size_t ValueIndex = 0;
        static constexpr std::size_t ErrorIndex = 1;

        std::variant<T, Error> Storage;
    };

    // Success without a value, or an Error. Corresponds to std::expected<void, Error>.
    //   ValidationResult Validate(...) { if (...) return MakeError(...); return MakeSuccess(); }
    //   if (!Validate(...).IsSuccess()) { ... }
    template <>
    class [[nodiscard]] Result<void>
    {
    public:
        using ValueType = void;

        // Success. MakeSuccess() says it by name.
        Result() = default;

        Result(const Unexpected& error)
            : StoredError(error.Value)
        {
        }

        [[nodiscard]] bool IsSuccess() const { return !StoredError.has_value(); }
        [[nodiscard]] bool HasError() const { return StoredError.has_value(); }
        explicit operator bool() const { return IsSuccess(); }

        // The same as IsSuccess(), under the name Result<T> uses, for code that handles both
        [[nodiscard]] bool HasValue() const { return IsSuccess(); }

        [[nodiscard]] const Error& GetError() const
        {
            FUDO_ASSERT_MSG(StoredError.has_value(), "Result::GetError called on a success");
            return *StoredError;
        }

    private:
        std::optional<Error> StoredError;   // Empty = success
    };

    // The result of checking settings or input (GridSpace, MaterialDef, ...)
    using ValidationResult = Result<void>;

    // A success, the counterpart of MakeError() for a ValidationResult: return MakeSuccess();
    [[nodiscard]] inline ValidationResult MakeSuccess()
    {
        return {};
    }
}
