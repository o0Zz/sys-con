#pragma once

#include "Thread.h"
#include <switch.h>
#include <functional>

namespace syscon
{
    /*
        Follows the console's power state through psc:pm. Before sleep or shutdown it runs
        on_sleep, on waking up on_wake; once the console has acknowledged a shutdown it
        signals ShutdownWaiter().
    */
    class PowerManager
    {
    public:
        PowerManager(std::function<void()> on_sleep, std::function<void()> on_wake);
        ~PowerManager();

        PowerManager(const PowerManager &) = delete;
        PowerManager &operator=(const PowerManager &) = delete;

        Result Start();

        Waiter ShutdownWaiter() { return waiterForUEvent(&m_shutdown_event); }

    private:
        void Run();

        std::function<void()> m_on_sleep;
        std::function<void()> m_on_wake;
        PscPmModule m_module{};
        bool m_module_open = false;
        UEvent m_shutdown_event;

        // on_sleep tears down every controller on this stack: destructor chains plus several
        // log lines, each driving newlib's stack-heavy vsnprintf. 0x1000 overflowed (the crash
        // report showed SP at the stack's floor).
        Thread m_thread;
    };
} // namespace syscon
