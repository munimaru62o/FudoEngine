#pragma once

#include <cstdint>
#include <memory>
#include <type_traits>
#include <utility>

#include "fudo/core/Api.h"
#include "fudo/core/Assert.h"

// Return values for failures the caller is expected to handle (invalid settings, edits out of range, duplicate IDs, ...). 
// Bugs in the code use FUDO_ASSERT instead.
//
// Result<T> follows the semantics of C++23 std::expected<T, Error> (construction from a value or from MakeError(), operator bool / * / ->),
// with names in the core's naming style (HasValue / GetValue / GetError / ValueOr).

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

    // Holds either a T or an Error.
    //   Result<int> Parse(...) { if (...) return MakeError(ErrorCode::InvalidArgument, "..."); return 42; }
    // Accessing the value of an error result (or the error of a value result) is a bug and is caught by FUDO_ASSERT.
    template <class T>
    class [[nodiscard]] Result
    {
        static_assert(!std::is_reference_v<T>, "Result<T&> is not supported");
        static_assert(!std::is_same_v<std::remove_cv_t<T>, Error>, "Result<Error> is not supported");
        static_assert(!std::is_same_v<std::remove_cv_t<T>, Unexpected>, "Result<Unexpected> is not supported");

    public:
        using ValueType = T;

        // From a value (implicit when U converts to T implicitly, like std::expected)
        template <class U = T>
            requires(std::is_constructible_v<T, U&&>
                && !std::is_same_v<std::remove_cvref_t<U>, Result>
                && !std::is_same_v<std::remove_cvref_t<U>, Unexpected>)
        explicit(!std::is_convertible_v<U&&, T>) Result(U&& value)
            : StoredValue(std::forward<U>(value))
            , HoldsValue(true)
        {
        }

        // From an error: return MakeError(...);
        Result(const Unexpected& error)
            : StoredError(error.Value)
            , HoldsValue(false)
        {
        }

        Result(const Result& other)
            requires std::is_copy_constructible_v<T>
        {
            ConstructFrom(other);
        }

        Result(Result&& other)
            requires std::is_move_constructible_v<T>
        {
            ConstructFrom(std::move(other));
        }

        // Assignment destroys the current content and constructs the new one. This is safe
        // because the core does not use exceptions (no constructor can throw halfway).
        Result& operator=(const Result& other)
            requires std::is_copy_constructible_v<T>
        {
            if (this != &other)
            {
                Destroy();
                ConstructFrom(other);
            }
            return *this;
        }

        Result& operator=(Result&& other)
            requires std::is_move_constructible_v<T>
        {
            if (this != &other)
            {
                Destroy();
                ConstructFrom(std::move(other));
            }
            return *this;
        }

        ~Result()
        {
            Destroy();
        }

        [[nodiscard]] bool HasValue() const { return HoldsValue; }
        explicit operator bool() const { return HoldsValue; }

        [[nodiscard]] T& GetValue() &
        {
            FUDO_ASSERT_MSG(HoldsValue, "Result::GetValue called on an error");
            return StoredValue;
        }

        [[nodiscard]] const T& GetValue() const&
        {
            FUDO_ASSERT_MSG(HoldsValue, "Result::GetValue called on an error");
            return StoredValue;
        }

        [[nodiscard]] T&& GetValue() &&
        {
            FUDO_ASSERT_MSG(HoldsValue, "Result::GetValue called on an error");
            return std::move(StoredValue);
        }

        [[nodiscard]] T& operator*() & { return GetValue(); }
        [[nodiscard]] const T& operator*() const& { return GetValue(); }
        [[nodiscard]] T&& operator*() && { return std::move(*this).GetValue(); }

        [[nodiscard]] T* operator->() { return std::addressof(GetValue()); }
        [[nodiscard]] const T* operator->() const { return std::addressof(GetValue()); }

        [[nodiscard]] const Error& GetError() const
        {
            FUDO_ASSERT_MSG(!HoldsValue, "Result::GetError called on a value");
            return StoredError;
        }

        // The value, or fallback if this is an error
        template <class U>
        [[nodiscard]] T ValueOr(U&& fallback) const&
        {
            return HoldsValue ? StoredValue : static_cast<T>(std::forward<U>(fallback));
        }

        template <class U>
        [[nodiscard]] T ValueOr(U&& fallback) &&
        {
            return HoldsValue ? std::move(StoredValue) : static_cast<T>(std::forward<U>(fallback));
        }

    private:
        // Starts the lifetime of the member that other holds. The current content must
        // already be destroyed (or never constructed).
        void ConstructFrom(const Result& other)
        {
            HoldsValue = other.HoldsValue;
            if (HoldsValue)
            {
                std::construct_at(std::addressof(StoredValue), other.StoredValue);
            }
            else
            {
                std::construct_at(std::addressof(StoredError), other.StoredError);
            }
        }

        void ConstructFrom(Result&& other)
        {
            HoldsValue = other.HoldsValue;
            if (HoldsValue)
            {
                std::construct_at(std::addressof(StoredValue), std::move(other.StoredValue));
            }
            else
            {
                std::construct_at(std::addressof(StoredError), other.StoredError);
            }
        }

        void Destroy()
        {
            if (HoldsValue)
            {
                std::destroy_at(std::addressof(StoredValue));
            }
        }

        union
        {
            T     StoredValue;
            Error StoredError;
        };
        bool HoldsValue;
    };

    // Success without a value, or an Error. Corresponds to std::expected<void, Error>.
    //   ValidationResult Validate(...) { if (...) return MakeError(...); return {}; }
    template <>
    class [[nodiscard]] Result<void>
    {
    public:
        using ValueType = void;

        // Success
        Result()
            : StoredError{}
            , HoldsValue(true)
        {
        }

        Result(const Unexpected& error)
            : StoredError(error.Value)
            , HoldsValue(false)
        {
        }

        [[nodiscard]] bool HasValue() const { return HoldsValue; }
        explicit operator bool() const { return HoldsValue; }

        [[nodiscard]] const Error& GetError() const
        {
            FUDO_ASSERT_MSG(!HoldsValue, "Result::GetError called on a success");
            return StoredError;
        }

    private:
        Error StoredError;
        bool  HoldsValue;
    };

    // The result of checking settings or input (GridSpace, MaterialDef, ...)
    using ValidationResult = Result<void>;
}
