#include "UdpDevice.h"
#include "SwitchLogger.h"
#include "drivers/NetworkController.h"

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>   // htons/htonl: <netinet/in.h> is not required to declare them, and newlib does not.
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cstring>

using namespace controllerlib;

namespace syscon
{
    namespace
    {
        constexpr u64 NetworkCheckIntervalNs = 500000000;
        constexpr u64 NetworkRequestTimeoutNs = 5000000000;
        constexpr u64 ErrorLogIntervalNs = 5000000000;
        // libnx documents this NIFM result for airplane mode or no network in reach.
        constexpr Result NoNetworkInReach = 0xd46ed;

        /*
            UDP only, and as small as it will go.

            The transfer memory libnx asks bsd:u for is
                sb_efficiency * page_round(tcp_tx_max + tcp_rx_max + udp_tx + udp_rx)
            (a zero max size reuses the initial one) and tmemCreate takes it from the process
            heap with __libnx_aligned_alloc. The heap is 256 KiB (INNER_HEAP_SIZE in
            LibnxRuntime.cpp) or 512 KiB (g_heap_memory in AmsRuntime.cpp), so the libnx
            defaults -- 0x234000, about 2.2 MiB -- do not merely waste memory, they fail
            outright. Do not reach for them.
        */
        constexpr SocketInitConfig g_socketInitConfig = {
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

    bool UdpEndpoint::ShouldLogError(u64 now)
    {
        if (now < m_nextErrorLog)
            return false;

        m_nextErrorLog = now + armNsToTicks(ErrorLogIntervalNs);
        return true;
    }

    Result UdpEndpoint::StartNetworkRequest(u64 now)
    {
        /*
            bsd:u is fetched through libnx's sm. The Atmosphere runtime brings up
            libstratosphere's sm rather than libnx's, and libnx's guard is reference counted,
            so opening and closing around this call is safe whichever build we are in.
        */
        const Result smResult = smInitialize();
        if (R_FAILED(smResult))
            return smResult;

        /*
            A bound socket is not enough on Horizon: until this process has an
            accepted nifm request, its bsd session is not attached to the active
            network interface and no datagram is ever delivered to it. bind()
            and poll() behave exactly as if the port were simply idle, which is
            what makes this worth doing explicitly rather than discovering it
            from an error.
        */
        Result rc = socketInitialize(&g_socketInitConfig);
        m_socketInitialized = R_SUCCEEDED(rc);
        if (R_SUCCEEDED(rc))
            rc = nifmInitialize(NifmServiceType_User);
        m_nifmInitialized = R_SUCCEEDED(rc);
        if (R_SUCCEEDED(rc))
        {
            rc = nifmCreateRequest(&m_request, true);
            m_requestCreated = R_SUCCEEDED(rc);
            // Submitting need not block on a router or wait for a state-change event.
            if (R_SUCCEEDED(rc))
                rc = nifmRequestSubmit(&m_request);
        }
        smExit();

        if (R_SUCCEEDED(rc))
            m_requestDeadline = now + armNsToTicks(NetworkRequestTimeoutNs);
        else
            ResetTransport();
        return rc;
    }

    void UdpEndpoint::ResetTransport()
    {
        if (m_socket >= 0)
        {
            close(m_socket);
            m_socket = -1;
            m_boundAddress = 0;
        }
        if (m_socketInitialized)
        {
            socketExit();
            m_socketInitialized = false;
        }
        if (m_requestCreated)
        {
            nifmRequestClose(&m_request);
            m_requestCreated = false;
        }
        if (m_nifmInitialized)
        {
            nifmExit();
            m_nifmInitialized = false;
        }
    }

    void UdpEndpoint::ServiceNetwork(u64 now)
    {
        if (now < m_nextCheck)
            return;
        m_nextCheck = now + armNsToTicks(NetworkCheckIntervalNs);

        if (!m_requestCreated)
        {
            const Result rc = StartNetworkRequest(now);
            if (R_FAILED(rc) && ShouldLogError(now))
                syscon::logger::LogWarning("NetworkPad: network setup failed (0x%08X); will retry", rc);
            return;
        }

        NifmRequestState state = NifmRequestState_Invalid;
        const Result stateResult = nifmGetRequestState(&m_request, &state);
        u32 address = 0;
        const bool haveAddress = R_SUCCEEDED(stateResult) && state == NifmRequestState_Available &&
                                 R_SUCCEEDED(nifmGetCurrentIpAddress(&address)) && address != 0;
        // Do not require public Internet access: we only need a working local interface.
        // The explicit no-network result also catches a disappearing interface with a cached IP.
        const bool linkDown = haveAddress &&
                              R_VALUE(nifmGetInternetConnectionStatus(nullptr, nullptr, nullptr)) == NoNetworkInReach;

        if (haveAddress && !linkDown && m_socket < 0)
        {
            if (!BindSocket(address, now))
                ResetTransport();
            return;
        }
        if (haveAddress && !linkDown && address == m_boundAddress)
            return;

        if (m_socket >= 0)
        {
            syscon::logger::LogInfo("NetworkPad: local network changed; releasing pad and reopening UDP");
            m_disconnectPending = true;
            ResetTransport();
        }
        else if (R_FAILED(stateResult) ||
                 (state != NifmRequestState_OnHold && state != NifmRequestState_Available) ||
                 now >= m_requestDeadline)
        {
            // A rejected request cannot make progress. A request still waiting for an
            // interface gets a bounded grace period rather than being cancelled continuously.
            ResetTransport();
        }
    }

    UdpEndpoint::UdpEndpoint(uint16_t port)
        : m_port(port)
    {
        m_descriptor.bLength = sizeof(EndpointDescriptor);
        m_descriptor.bDescriptorType = 0x05; // USB_DT_ENDPOINT
        m_descriptor.bEndpointAddress = USB_ENDPOINT_IN | 0x01;
        m_descriptor.bmAttributes = 0x03; // interrupt
        m_descriptor.wMaxPacketSize = 64;
        m_descriptor.bInterval = 1;
    }

    UdpEndpoint::~UdpEndpoint()
    {
        Close();
    }

    Status UdpEndpoint::Open(int maxPacketSize)
    {
        (void)maxPacketSize;
        m_open = true;
        return Status::Success;
    }

    bool UdpEndpoint::BindSocket(u32 address, u64 now)
    {
        m_socket = socket(AF_INET, SOCK_DGRAM, 0);
        if (m_socket < 0)
        {
            if (ShouldLogError(now))
                syscon::logger::LogError("NetworkPad: socket() failed (errno %d); will retry", errno);
            return false;
        }

        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_port = htons(m_port);
        addr.sin_addr.s_addr = htonl(INADDR_ANY);

        if (bind(m_socket, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) < 0)
        {
            if (ShouldLogError(now))
                syscon::logger::LogError("NetworkPad: bind() to port %d failed (errno %d); will retry", m_port, errno);
            return false;
        }

        /*
            Non-blocking for good: the wait is done by poll() in Read(), so a zero timeout can
            return immediately. BaseController::ReadNextBuffer probes with a zero timeout before
            it blocks, and ReadEndpointLatest drains with one in a loop; a blocking recv would
            turn either into a stall.
        */
        if (fcntl(m_socket, F_SETFL, O_NONBLOCK) < 0)
        {
            if (ShouldLogError(now))
                syscon::logger::LogError("NetworkPad: fcntl(O_NONBLOCK) failed (errno %d); will retry", errno);
            return false;
        }

        m_boundAddress = address;
        syscon::logger::LogInfo("NetworkPad: listening on UDP port %d", m_port);

        return true;
    }

    void UdpEndpoint::Close()
    {
        m_open = false;
        ResetTransport();
        m_disconnectPending = false;
        m_nextCheck = 0;
        m_nextErrorLog = 0;
    }

    Status UdpEndpoint::ReportDisconnect(uint8_t *outBuffer, size_t *bufferSizeInOut)
    {
        if (*bufferSizeInOut < sizeof(NetworkPadReport))
            return Status::UnexpectedData;

        // Use the normal pad-disconnect path, including releasing the virtual HID slot.
        NetworkPadReport report{};
        report.magic = NetworkPadReportMagic;
        report.version = NetworkPadReportVersion;
        report.accel[1] = 9.80665f;
        memcpy(outBuffer, &report, sizeof(report));
        *bufferSizeInOut = sizeof(report);
        m_disconnectPending = false;
        return Status::Success;
    }

    Status UdpEndpoint::Write(const uint8_t *inBuffer, size_t bufferSize)
    {
        (void)inBuffer;
        (void)bufferSize;
        return Status::NotImplemented;
    }

    Status UdpEndpoint::Read(uint8_t *outBuffer, size_t *bufferSizeInOut, uint64_t aTimeoutUs)
    {
        if (!m_open)
            return Status::InvalidEndpoint;

        ServiceNetwork(armGetSystemTick());
        if (m_disconnectPending)
            return ReportDisconnect(outBuffer, bufferSizeInOut);
        if (m_socket < 0)
        {
            // Preserve the poller's usual pacing even when no BSD fd exists.
            if (aTimeoutUs > 0)
                svcSleepThread(static_cast<s64>(aTimeoutUs) * 1000);
            return Status::Timeout;
        }

        if (aTimeoutUs > 0)
        {
            /*
                poll() with a single fd uses alloca, not the heap (socket.c compares against
                __nx_pollfd_sb_max_fds, which is 64), so this stays allocation-free -- which
                matters on a 512 KiB heap and an 8 KiB polling-thread stack.

                Round the timeout up: a sub-millisecond value truncating to 0 would turn the
                pacing wait into a busy loop on core 3.
            */
            struct pollfd pfd;
            pfd.fd = m_socket;
            pfd.events = POLLIN;
            pfd.revents = 0;

            /*
                poll() only paces this read: its result is advisory and we fall through either
                way. The socket is O_NONBLOCK, so the recv below returns EAGAIN immediately when
                nothing is queued and is the authoritative answer.
            */
            poll(&pfd, 1, static_cast<int>((aTimeoutUs + 999) / 1000));
        }

        const ssize_t received = recv(m_socket, outBuffer, *bufferSizeInOut, 0);
        if (received < 0)
        {
            const int readError = errno;
            if (readError == EAGAIN || readError == EWOULDBLOCK || readError == EINTR)
                return Status::Timeout;

            const u64 now = armGetSystemTick();
            if (ShouldLogError(now))
                syscon::logger::LogWarning("NetworkPad: recv failed (errno %d); reopening UDP", readError);
            ResetTransport();
            m_nextCheck = now + armNsToTicks(NetworkCheckIntervalNs);
            m_disconnectPending = true;
            return ReportDisconnect(outBuffer, bufferSizeInOut);
        }

        *bufferSizeInOut = static_cast<size_t>(received);
        return Status::Success;
    }

    IUSBEndpoint::Direction UdpEndpoint::GetDirection()
    {
        return USB_ENDPOINT_IN;
    }

    IUSBEndpoint::EndpointDescriptor *UdpEndpoint::GetDescriptor()
    {
        return &m_descriptor;
    }

    UdpInterface::UdpInterface(uint16_t port)
        : m_inEndpoint(std::make_unique<UdpEndpoint>(port))
    {
        m_descriptor.bLength = sizeof(InterfaceDescriptor);
        m_descriptor.bDescriptorType = 0x04; // USB_DT_INTERFACE
        m_descriptor.bInterfaceNumber = 0;
        m_descriptor.bAlternateSetting = 0;
        m_descriptor.bNumEndpoints = 1;
        m_descriptor.bInterfaceClass = 0xFF; // vendor specific
        m_descriptor.bInterfaceSubClass = 0;
        m_descriptor.bInterfaceProtocol = 0;
        m_descriptor.iInterface = 0;
    }

    UdpInterface::~UdpInterface()
    {
    }

    Status UdpInterface::Open()
    {
        return Status::Success;
    }

    void UdpInterface::Close()
    {
        m_inEndpoint->Close();
    }

    Status UdpInterface::ControlTransferInput(uint8_t bmRequestType, uint8_t bmRequest, uint16_t wValue, uint16_t wIndex, void *buffer, uint16_t *wLength)
    {
        (void)bmRequestType;
        (void)bmRequest;
        (void)wValue;
        (void)wIndex;
        (void)buffer;
        (void)wLength;
        return Status::NotImplemented;
    }

    Status UdpInterface::ControlTransferOutput(uint8_t bmRequestType, uint8_t bmRequest, uint16_t wValue, uint16_t wIndex, const void *buffer, uint16_t wLength)
    {
        (void)bmRequestType;
        (void)bmRequest;
        (void)wValue;
        (void)wIndex;
        (void)buffer;
        (void)wLength;
        return Status::NotImplemented;
    }

    IUSBEndpoint *UdpInterface::GetEndpoint(IUSBEndpoint::Direction direction, uint8_t index)
    {
        if (direction == IUSBEndpoint::USB_ENDPOINT_IN && index == 0)
            return m_inEndpoint.get();

        return nullptr;
    }

    IUSBInterface::InterfaceDescriptor *UdpInterface::GetDescriptor()
    {
        return &m_descriptor;
    }

    UdpDevice::UdpDevice(uint16_t port)
    {
        m_vendorID = VendorId;
        m_productID = ProductId;
        m_interfaces.push_back(std::make_unique<UdpInterface>(port));
    }

    UdpDevice::~UdpDevice()
    {
        Close();
    }

    Status UdpDevice::Open()
    {
        return Status::Success;
    }

    void UdpDevice::Close()
    {
        for (auto &&interface : m_interfaces)
            interface->Close();
    }
} // namespace syscon
