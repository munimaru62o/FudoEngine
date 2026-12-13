// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

#include "Fakes/AssertSpy.h"
#include "fudo/core/CommandQueue.h"
#include "fudo/core/Coord.h"

using fudo::core::CellCoord;
using fudo::core::CommandQueue;

namespace
{
    struct TestCommand
    {
        int32_t Id;
    };

    // Collects the ids of the commands that ConsumeAll gives
    std::vector<int32_t> ConsumeIds(CommandQueue<TestCommand>& queue)
    {
        std::vector<int32_t> ids;
        queue.ConsumeAll([&ids](const TestCommand& command) { ids.push_back(command.Id); });
        return ids;
    }
}

TEST_CASE("A new queue has no commands", "[core][command-queue]")
{
    CommandQueue<TestCommand> queue;
    CHECK(queue.IsEmpty());
    CHECK(queue.GetCount() == 0);
    CHECK(ConsumeIds(queue).empty());
}

TEST_CASE("ConsumeAll gives the commands in the order they were pushed and removes them", "[core][command-queue]")
{
    CommandQueue<TestCommand> queue;
    queue.Push(TestCommand{ 3 });
    queue.Push(TestCommand{ 1 });
    queue.Push(TestCommand{ 2 });
    CHECK_FALSE(queue.IsEmpty());
    CHECK(queue.GetCount() == 3);

    CHECK(ConsumeIds(queue) == std::vector<int32_t>{ 3, 1, 2 });
    CHECK(queue.IsEmpty());
    CHECK(queue.GetCount() == 0);

    // The consumed commands are not given again
    CHECK(ConsumeIds(queue).empty());
}

TEST_CASE("Commands pushed after ConsumeAll are given by the next ConsumeAll", "[core][command-queue]")
{
    CommandQueue<TestCommand> queue;
    queue.Push(TestCommand{ 1 });
    CHECK(ConsumeIds(queue) == std::vector<int32_t>{ 1 });

    queue.Push(TestCommand{ 2 });
    queue.Push(TestCommand{ 3 });
    CHECK(ConsumeIds(queue) == std::vector<int32_t>{ 2, 3 });
}

TEST_CASE("Commands pushed from the ConsumeAll callback are kept for the next ConsumeAll", "[core][command-queue]")
{
    CommandQueue<TestCommand> queue;
    queue.Push(TestCommand{ 1 });
    queue.Push(TestCommand{ 2 });

    // Like a coupling rule that reacts to each applied edit with a follow-up edit.
    // Enough follow-ups are pushed to reallocate the pending array, which must not affect the array being read.
    constexpr int32_t FollowUpsPerCommand = 64;
    constexpr int32_t FollowUpIdStride = 1000;   // Follow-up ids are command.Id * stride + i, so each one is distinct
    std::vector<int32_t> given;
    queue.ConsumeAll([&](const TestCommand& command)
    {
        given.push_back(command.Id);
        for (int32_t i = 0; i < FollowUpsPerCommand; ++i)
        {
            queue.Push(TestCommand{ command.Id * FollowUpIdStride + i });
        }
    });
    CHECK(given == std::vector<int32_t>{ 1, 2 });
    CHECK(queue.GetCount() == 2 * FollowUpsPerCommand);

    std::vector<int32_t> expected;
    for (const int32_t id : { 1, 2 })
    {
        for (int32_t i = 0; i < FollowUpsPerCommand; ++i)
        {
            expected.push_back(id * FollowUpIdStride + i);
        }
    }
    CHECK(ConsumeIds(queue) == expected);
    CHECK(queue.IsEmpty());
}

TEST_CASE("GetCount counts only the commands waiting for the next ConsumeAll", "[core][command-queue]")
{
    CommandQueue<TestCommand> queue;
    queue.Push(TestCommand{ 1 });
    queue.Push(TestCommand{ 2 });

    std::vector<int32_t> countsInCallback;
    queue.ConsumeAll([&](const TestCommand& command)
    {
        countsInCallback.push_back(queue.GetCount());
        queue.Push(TestCommand{ command.Id + 10 });
    });

    // The commands being consumed are not counted
    CHECK(countsInCallback == std::vector<int32_t>{ 0, 1 });
    CHECK(queue.GetCount() == 2);
}

TEST_CASE("Push moves a command passed as an rvalue", "[core][command-queue]")
{
    // A command with data on the heap, such as a list of cells to edit
    struct CellListCommand
    {
        std::vector<CellCoord> Cells;
    };

    CommandQueue<CellListCommand> queue;
    CellListCommand command{ { CellCoord{ 0, 0, 0 }, CellCoord{ 1, 2, 3 } } };
    const CellCoord* const cellsData = command.Cells.data();
    queue.Push(std::move(command));

    const CellCoord* givenData = nullptr;
    std::size_t givenCount = 0;
    queue.ConsumeAll([&](const CellListCommand& given)
    {
        givenData = given.Cells.data();
        givenCount = given.Cells.size();
    });
    CHECK(givenCount == 2);
    CHECK(givenData == cellsData);   // The same array, so it was moved and not copied
}

TEST_CASE("A queue holds commands of different kinds as a std::variant", "[core][command-queue]")
{
    // The form a module's commands are expected to take, e.g. digging and placing for the terrain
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

    CommandQueue<EditCommand> queue;
    queue.Push(DigCommand{ CellCoord{ 1, 0, 0 } });
    queue.Push(PlaceCommand{ CellCoord{ 2, 0, 0 }, 5 });

    std::vector<std::size_t> kinds;
    queue.ConsumeAll([&kinds](const EditCommand& command) { kinds.push_back(command.index()); });
    CHECK(kinds == std::vector<std::size_t>{ 0, 1 });
}

TEST_CASE("A moved queue keeps its commands", "[core][command-queue]")
{
    CommandQueue<TestCommand> source;
    source.Push(TestCommand{ 1 });
    source.Push(TestCommand{ 2 });

    CommandQueue<TestCommand> moved(std::move(source));
    CHECK(ConsumeIds(moved) == std::vector<int32_t>{ 1, 2 });

    CommandQueue<TestCommand> assigned;
    assigned.Push(TestCommand{ 9 });
    assigned = std::move(moved);
    moved = CommandQueue<TestCommand>();   // A moved-from queue can be assigned again
    assigned.Push(TestCommand{ 3 });
    CHECK(ConsumeIds(assigned) == std::vector<int32_t>{ 3 });
}

#if FUDO_ENABLE_ASSERTS
TEST_CASE("ConsumeAll called from its own callback asserts and does nothing", "[core][command-queue]")
{
    CommandQueue<TestCommand> queue;
    queue.Push(TestCommand{ 1 });
    queue.Push(TestCommand{ 2 });

    const fudo::test::ScopedAssertSpy spy;
    std::vector<int32_t> given;
    std::vector<int32_t> givenByNested;
    queue.ConsumeAll([&](const TestCommand& command)
    {
        given.push_back(command.Id);
        queue.ConsumeAll([&givenByNested](const TestCommand& nested) { givenByNested.push_back(nested.Id); });
    });

    CHECK(spy.GetFailureCount() == 2);
    CHECK(given == std::vector<int32_t>{ 1, 2 });
    CHECK(givenByNested.empty());
    CHECK(queue.IsEmpty());
}
#endif
