#pragma once
#include <switch.h>
#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>

namespace syscon
{
    /*
        A libnx thread that owns its stack, allocated by the first Start(), and is stopped and
        joined by its destructor.

        The body polls IsStopRequested() or waits on StopWaiter(). Stop() signals both and also
        cancels the thread's current wait, for a body blocked in svcReplyAndReceive or a USB
        transfer, which wait on kernel handles only. libnx's waitObjects retries a cancelled
        wait, so a body waiting on StopWaiter() still sees the stop event.
    */
    class Thread
    {
    public:
        // priority 0x00-0x3F (0x2C is a main thread's usual one); core -2 means any core.
        Thread(size_t stack_size, int priority, int core);
        ~Thread();

        Thread(const Thread &) = delete;
        Thread &operator=(const Thread &) = delete;

        Result Start(std::function<void()> body);
        void Stop();

        bool IsStopRequested() const { return m_stop_requested; }
        Waiter StopWaiter() { return waiterForUEvent(&m_stop_event); }

    private:
        static void Entry(void *self);

        struct PageDeleter
        {
            void operator()(u8 *stack) const;
        };

        std::unique_ptr<u8, PageDeleter> m_stack;
        size_t m_stack_size;
        int m_priority;
        int m_core;
        std::function<void()> m_body;
        ::Thread m_thread{};
        UEvent m_stop_event;
        std::atomic<bool> m_stop_requested{false};
    };
} // namespace syscon
