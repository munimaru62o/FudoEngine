// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <concepts>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace fudo::core
{
template <class Signature>
class FunctionRef;

/**
 * @class FunctionRef
 * @brief A reference to something that can be called, e.g. a lambda, for a parameter of a function that is not a template.
 *
 * A function that takes its callback as a FunctionRef can be implemented in a .cpp file.
 * It never allocates and does not copy the callback, but each call goes through a pointer and is not inlined.
 * So it is for callbacks that are called a few times for much work.
 * One that is called for every cell is better taken as a template argument.
 *
 * Usage:
 * @code
 * void ForEachGap(FunctionRef<void(const Gap&)> fn);   // Implemented in a .cpp file
 *
 * ForEachGap([&](const Gap& gap) { ... });
 * @endcode
 *
 * @warning It does not own what it refers to. Use it only as a parameter:
 *          one that is kept (e.g. in a member or a local variable) dangles when the lambda it was made from is destroyed.
 * @note A function is passed as a pointer (&Function) or through a lambda.
 */
template <class Return, class... Args>
class FunctionRef<Return(Args...)>
{
    // A callback that returns a value could be converted to a reference to a temporary, which dangles as soon as the call returns
    static_assert(!std::is_reference_v<Return>, "a FunctionRef must not return a reference. Return a pointer instead");

  public:
    /** Not explicit, so a lambda can be passed as it is. */
    template <class Fn>
        requires(!std::same_as<std::remove_cvref_t<Fn>, FunctionRef>
                    && std::is_object_v<std::remove_reference_t<Fn>>
                    && std::is_invocable_r_v<Return, std::remove_reference_t<Fn>&, Args...>)
    FunctionRef(Fn&& fn)
        // const and volatile are only taken away to store the pointer. Call gives them back
        : Object(const_cast<void*>(static_cast<const volatile void*>(std::addressof(fn))))
        , Function(&Call<std::remove_reference_t<Fn>>)
    {
    }

  public:
    Return operator()(Args... args) const { return Function(Object, std::forward<Args>(args)...); }

  private:
    /** Calls the object as the type it was made from. */
    template <class Fn>
    static Return Call(void* object, Args... args)
    {
        Fn& fn = *static_cast<Fn*>(object);
        if constexpr (std::is_void_v<Return>)
        {
            std::invoke(fn, std::forward<Args>(args)...);
        }
        else
        {
            return std::invoke(fn, std::forward<Args>(args)...);
        }
    }

  private:
    void* Object;
    Return (*Function)(void*, Args...);
};
} // namespace fudo::core
