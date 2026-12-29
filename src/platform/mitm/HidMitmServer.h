#pragma once
#include <switch.h>

namespace syscon
{
    /*
        The hid MITM (config mode=mitm), the HidSharedMemoryManager it feeds and sys-con's own
        session on the real hid, from Start() to the destructor. One per process.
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
        bool m_hid_open = false;
        bool m_started = false;
    };
} // namespace syscon
