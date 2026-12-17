// Copyright (c) 2026 munimaru62o
// See the LICENSE file for the license terms.

#pragma once

#include <concepts>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "fudo/core/base/Assert.h"

namespace fudo::core
{
/**
 * @class CommandQueue
 * @brief A queue of edit commands, applied together at a step boundary instead of changing the data right away.
 *
 * The code that wants a change (input from the host, a coupling rule between modules, ...) pushes a command,
 * and the module that owns the data takes all the commands at the start of its step and applies them in order.
 * So the data never changes in the middle of a step, and every reader of one step sees the same state.
 *
 * The queue only keeps the commands in order. It does not know what they mean or how to apply them.
 * Commands are meant to be plain data (what to change), not callables (how to change it),
 * so they can be checked in tests and recorded to replay the same input.
 *
 * Usage:
 * @code
 * queue.Push(DigCommand{ cell });
 *
 * // At the start of the step
 * queue.ConsumeAll([&](const DigCommand& command) { terrain.Apply(command); });
 * @endcode
 *
 * @tparam T The command type of one module (e.g. a std::variant of terrain edits, or a struct for adding water).
 * @note Commands pushed while ConsumeAll is running (e.g. by a coupling rule reacting to an applied edit)
 *       are kept for the next ConsumeAll, so one step applies only the commands that were there when it started.
 * @warning Not thread-safe. Push and ConsumeAll have to be called from one thread at a time.
 */
template <class T>
class CommandQueue
{
  public:
    using ValueType = T;

  public:
    CommandQueue() = default;

    // Move-only like the grids, so the commands of one step are not applied twice by mistake.
    // The move is noexcept so that a queue can be stored in a Result.
    CommandQueue(const CommandQueue&) = delete;
    CommandQueue(CommandQueue&&) noexcept = default;
    ~CommandQueue() = default;

  public:
    CommandQueue& operator=(const CommandQueue&) = delete;
    CommandQueue& operator=(CommandQueue&&) noexcept = default;

  public:
    /** The number of commands waiting for the next ConsumeAll. Commands being consumed are not counted. */
    [[nodiscard]] int32_t GetCount() const { return static_cast<int32_t>(Pending.size()); }

    [[nodiscard]] bool IsEmpty() const { return Pending.empty(); }

    void Push(const T& command) { Pending.push_back(command); }

    void Push(T&& command) { Pending.push_back(std::move(command)); }

    /**
     * Gives every command pushed before this call to fn, in the order they were pushed,
     * and removes them from the queue.
     *
     * @param fn Called as fn(const T&) for each command.
     *           It may push to this queue. Those commands are kept for the next ConsumeAll.
     * @warning fn must not call ConsumeAll on this queue (asserts, and the nested call does nothing).
     */
    template <class Fn>
        requires std::invocable<Fn&, const T&>
    void ConsumeAll(Fn&& fn)
    {
        // The nested call is ignored, so the commands being consumed are not given twice
        FUDO_ASSERT_MSG(!ConsumeInProgress, "ConsumeAll must not be called from a ConsumeAll callback of the same queue");
        if (ConsumeInProgress) [[unlikely]]
        {
            return;
        }

        // Take the pending commands, so commands pushed by fn go to the emptied Pending
        // and do not reallocate the array being read.
        // The two arrays swap roles at every call and keep their capacity,
        // so a queue that gets a similar number of commands every step stops allocating.
        std::swap(Pending, Consuming);
        ConsumeInProgress = true;
        for (const T& command : Consuming)
        {
            // Through std::invoke, the same way std::invocable checks fn
            std::invoke(fn, command);
        }
        ConsumeInProgress = false;
        Consuming.clear();
    }

  private:
    /** Commands waiting for the next ConsumeAll, in the order they were pushed. */
    std::vector<T> Pending;

    /** Commands being given to fn. Empty outside ConsumeAll. */
    std::vector<T> Consuming;

    /**
     * True while ConsumeAll is running.
     * Kept in every build, so the class layout does not depend on FUDO_ENABLE_ASSERTS.
     */
    bool ConsumeInProgress = false;
};
} // namespace fudo::core
