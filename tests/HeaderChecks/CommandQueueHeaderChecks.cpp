// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

// Compiles CommandQueue.h with the core settings (see tests/CMakeLists.txt).
// The explicit instantiation compiles every non-template member function.
// ConsumeAll is a template that is only compiled where it is called, so it is called here.

#include <cstdint>
#include <type_traits>
#include <variant>

#include "fudo/core/CommandQueue.h"
#include "fudo/core/Coord.h"

namespace fudo::core
{
    namespace
    {
        // The form a module's commands are expected to take: plain structs, several kinds in a std::variant
        struct DigCommand
        {
            CellCoord Cell;
        };
        struct PlaceCommand
        {
            CellCoord Cell;
            uint16_t  Material;
        };
        using EditCommand = std::variant<DigCommand, PlaceCommand>;
    }
}

template class fudo::core::CommandQueue<fudo::core::EditCommand>;

namespace fudo::core
{
    namespace
    {
        using Queue = CommandQueue<EditCommand>;
        static_assert(std::is_nothrow_move_constructible_v<Queue>);
        static_assert(std::is_nothrow_move_assignable_v<Queue>);
        static_assert(!std::is_copy_constructible_v<Queue>);
        static_assert(!std::is_copy_assignable_v<Queue>);

        // ConsumeAll accepts only a function that can be called with const T&
        template <class Fn>
        constexpr bool CanConsumeWith = requires(Queue& queue, Fn fn) { queue.ConsumeAll(fn); };
        static_assert(CanConsumeWith<void (*)(const EditCommand&)>);
        static_assert(CanConsumeWith<void (*)(EditCommand)>);   // Taking a copy is also fine
        static_assert(!CanConsumeWith<void (*)(int)>);
        static_assert(!CanConsumeWith<void (*)(EditCommand&)>);   // Commands are given as const

        [[maybe_unused]] int32_t UseCommandQueue()
        {
            Queue queue;
            queue.Push(DigCommand{ CellCoord{ 0, 0, 0 } });
            const EditCommand place = PlaceCommand{ CellCoord{ 1, 0, 0 }, 1 };
            queue.Push(place);

            int32_t count = 0;
            queue.ConsumeAll([&count](const EditCommand&) { ++count; });
            return count + queue.GetCount() + (queue.IsEmpty() ? 1 : 0);
        }

        // ConsumeAll calls fn through std::invoke, the same way std::invocable checks it,
        // so anything the constraint accepts also compiles, including a pointer to a member of T
        [[maybe_unused]] void ConsumeWithMemberPointer()
        {
            CommandQueue<DigCommand> queue;
            queue.Push(DigCommand{ CellCoord{ 0, 0, 0 } });
            queue.ConsumeAll(&DigCommand::Cell);
        }
    }
}
