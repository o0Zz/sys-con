#pragma once
#include <switch.h>

namespace syscon
{
    /*
        The hid MITM (config mode=mitm) and the HidSharedMemoryManager it feeds, from Start()
        to the destructor. One per process.
    */
    class HidMitmServer
    {
    public:
        HidMitmServer() = default;
        ~HidMitmServer();

        HidMitmServer(const HidMitmServer &) = delete;
        HidMitmServer &operator=(const HidMitmServer &) = delete;

        Result Start();

    private:
        bool m_started = false;
    };
} // namespace syscon
