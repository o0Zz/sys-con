#pragma once
#include <switch.h>

namespace syscon
{
    /*
        The hid MITM (config mode=mitm) and the HidSharedMemoryManager it feeds, from Start()
        to the destructor. Implemented by the server in src/platform/libnx/HidMitmServer.cpp;
        there is one per process.
    */
    class HidMitm
    {
    public:
        HidMitm() = default;
        ~HidMitm();

        HidMitm(const HidMitm &) = delete;
        HidMitm &operator=(const HidMitm &) = delete;

        Result Start();

    private:
        bool m_started = false;
    };
} // namespace syscon
