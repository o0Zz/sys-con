#include "UdpSocketDriver.h"
#include "Log.h"

namespace syscon
{
    namespace
    {
        /*
            UDP only, and as small as it will go.

            The transfer memory libnx asks bsd:u for is
                sb_efficiency * page_round(tcp_tx_max + tcp_rx_max + udp_tx + udp_rx)
            (a zero max size reuses the initial one) and tmemCreate takes it from the process
            heap with __libnx_aligned_alloc. The heap is a few hundred KiB (INNER_HEAP_SIZE in
            Runtime.cpp), so the libnx defaults -- 0x234000, about 2.2 MiB -- do not merely waste memory, they fail
            outright. Do not reach for them.
        */
        constexpr SocketInitConfig SocketConfig = {
            // The pad never opens a TCP socket, so TCP gets one page each; the
            // UDP buffers keep Nintendo's sizes, since undersized ones bind and
            // poll but never deliver a datagram. That is 60 KiB out of the heap.
            .tcp_tx_buf_size = 0x1000,
            .tcp_rx_buf_size = 0x1000,
            .tcp_tx_buf_max_size = 0,
            .tcp_rx_buf_max_size = 0,
            .udp_tx_buf_size = 0x2400,
            .udp_rx_buf_size = 0xA500,
            .sb_efficiency = 1,
            // Session count does not enter the transfer-memory formula, so
            // this costs nothing.
            .num_bsd_sessions = 3,
            .bsd_service_type = BsdServiceType_User,
        };
    } // namespace

    Result UdpSocketDriver::Start()
    {
        if (m_started)
            return 0;

        /*
            bsd:u is fetched through libnx's sm. libnx's guard is reference counted, so
            opening and closing around this call is safe.
        */
        Result rc = smInitialize();
        if (R_FAILED(rc))
        {
            syscon::LogError("NetworkPad: smInitialize failed (0x%08X)", rc);
            return rc;
        }

        rc = socketInitialize(&SocketConfig);
        if (R_FAILED(rc))
        {
            smExit();
            syscon::LogError("NetworkPad: socketInitialize failed (0x%08X)", rc);
            return rc;
        }

        rc = nifmInitialize(NifmServiceType_User);
        if (R_FAILED(rc))
        {
            socketExit();
            smExit();
            syscon::LogError("NetworkPad: nifmInitialize failed (0x%08X)", rc);
            return rc;
        }

        smExit();

        m_started = true;
        syscon::LogDebug("NetworkPad: socket driver up");

        return 0;
    }

    UdpSocketDriver::~UdpSocketDriver()
    {
        if (!m_started)
            return;

        nifmExit();
        socketExit();
    }
} // namespace syscon
