#pragma once
#include <switch.h>

namespace syscon
{
    /*
        Brings up the libnx BSD socket driver for UDP only.

        This is emphatically not socketInitializeDefault(): that asks for ~2.2 MiB of transfer
        memory (sb_efficiency * page_round(tcp_tx_max + tcp_rx_max + udp_tx + udp_rx), see
        libnx's bsd.c), which tmemCreate takes from the few-hundred-KiB process heap. Minimal TCP
        buffers and sb_efficiency 1 bring it down
        to 60 KiB (see SocketConfig).

        Also brings up nifm, which each endpoint needs for its network request.

        Start() returns a Horizon Result and never aborts, because bsd:u may simply not be up
        yet; calling it again once it succeeded does nothing. The destructor shuts the driver
        down, so it must outlive every UdpDevice.
    */
    class UdpSocketDriver
    {
    public:
        UdpSocketDriver() = default;
        ~UdpSocketDriver();

        UdpSocketDriver(const UdpSocketDriver &) = delete;
        UdpSocketDriver &operator=(const UdpSocketDriver &) = delete;

        Result Start();

    private:
        bool m_started = false;
    };
} // namespace syscon
