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
        bool g_socket_initialized = false;

        constexpr u64 NetworkCheckIntervalNs = 500000000;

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

    Result UdpSocketInitialize()
    {
        if (g_socket_initialized)
            return 0;

        /*
            bsd:u is fetched through libnx's sm. The Atmosphere runtime brings up
            libstratosphere's sm rather than libnx's, and libnx's guard is reference counted,
            so opening and closing around this call is safe whichever build we are in.
        */
        Result rc = smInitialize();
        if (R_FAILED(rc))
        {
            syscon::logger::LogError("NetworkPad: smInitialize failed (0x%08X)", rc);
            return rc;
        }

        rc = socketInitialize(&g_socketInitConfig);
        if (R_FAILED(rc))
        {
            smExit();
            syscon::logger::LogError("NetworkPad: socketInitialize failed (0x%08X)", rc);
            return rc;
        }

        rc = nifmInitialize(NifmServiceType_User);
        if (R_FAILED(rc))
        {
            socketExit();
            smExit();
            syscon::logger::LogError("NetworkPad: nifmInitialize failed (0x%08X)", rc);
            return rc;
        }

        smExit();

        g_socket_initialized = true;
        syscon::logger::LogDebug("NetworkPad: socket driver up");

        return 0;
    }

    void UdpSocketFinalize()
    {
        if (!g_socket_initialized)
            return;

        nifmExit();
        socketExit();

        g_socket_initialized = false;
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

        if (m_requestCreated)
            return Status::Success;

        /*
            A bound socket is not enough on Horizon: until this process has an
            accepted nifm request, its bsd session is not attached to the active
            network interface and no datagram is ever delivered to it. bind()
            and poll() behave exactly as if the port were simply idle.

            nifm drops the request when the network goes away (Wi-Fi off, out of
            range) and never resubmits it on its own, so ServiceNetwork() keeps
            it submitted and binds the socket only while it is Available.
        */
        const Result rc = nifmCreateRequest(&m_request, true);
        if (R_FAILED(rc))
        {
            syscon::logger::LogError("NetworkPad: nifmCreateRequest failed (0x%08X)", rc);
            return Status::OpenFailed;
        }

        m_requestCreated = true;
        return Status::Success;
    }

    void UdpEndpoint::Close()
    {
        CloseSocket();

        if (m_requestCreated)
        {
            nifmRequestClose(&m_request);
            m_requestCreated = false;
        }

        m_disconnectPending = false;
        m_nextCheck = 0;
    }

    void UdpEndpoint::ServiceNetwork()
    {
        const u64 now = armGetSystemTick();
        if (now < m_nextCheck)
            return;
        m_nextCheck = now + armNsToTicks(NetworkCheckIntervalNs);

        NifmRequestState state = NifmRequestState_Invalid;
        Result rc = nifmGetRequestState(&m_request, &state);
        if (R_FAILED(rc))
        {
            if (FirstFailure())
                syscon::logger::LogError("NetworkPad: nifmGetRequestState failed (0x%08X)", rc);
            return;
        }

        if (state == NifmRequestState_Available)
        {
            if (m_socket < 0)
                BindSocket();
            return;
        }

        if (m_socket >= 0)
        {
            syscon::logger::LogInfo("NetworkPad: network lost, releasing the pad");
            CloseSocket();
            m_disconnectPending = true;
        }

        if (state == NifmRequestState_Unknown1)
        {
            rc = nifmRequestSubmit(&m_request);
            if (R_FAILED(rc) && FirstFailure())
                syscon::logger::LogError("NetworkPad: nifmRequestSubmit failed (0x%08X)", rc);
        }
    }

    void UdpEndpoint::BindSocket()
    {
        m_socket = socket(AF_INET, SOCK_DGRAM, 0);
        if (m_socket < 0)
        {
            if (FirstFailure())
                syscon::logger::LogError("NetworkPad: socket() failed (errno %d)", errno);
            return;
        }

        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_port = htons(m_port);
        addr.sin_addr.s_addr = htonl(INADDR_ANY);

        if (bind(m_socket, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) < 0)
        {
            if (FirstFailure())
                syscon::logger::LogError("NetworkPad: bind() to port %d failed (errno %d)", m_port, errno);
            CloseSocket();
            return;
        }

        /*
            Non-blocking for good: the wait is done by poll() in Read(), so a zero timeout can
            return immediately. BaseController::ReadNextBuffer probes with a zero timeout before
            it blocks, and ReadEndpointLatest drains with one in a loop; a blocking recv would
            turn either into a stall.
        */
        if (fcntl(m_socket, F_SETFL, O_NONBLOCK) < 0)
        {
            if (FirstFailure())
                syscon::logger::LogError("NetworkPad: fcntl(O_NONBLOCK) failed (errno %d)", errno);
            CloseSocket();
            return;
        }

        m_failureLogged = false;
        syscon::logger::LogInfo("NetworkPad: listening on UDP port %d", m_port);
    }

    void UdpEndpoint::CloseSocket()
    {
        if (m_socket < 0)
            return;

        close(m_socket);
        m_socket = -1;
    }

    bool UdpEndpoint::FirstFailure()
    {
        if (m_failureLogged)
            return false;

        m_failureLogged = true;
        return true;
    }

    // Detaches the pad through the driver's own path, so nothing it held stays pressed.
    Status UdpEndpoint::ReportDisconnect(uint8_t *outBuffer, size_t *bufferSizeInOut)
    {
        if (*bufferSizeInOut < sizeof(NetworkPadReport))
            return Status::UnexpectedData;

        NetworkPadReport report{};
        report.magic = NetworkPadReportMagic;
        report.version = NetworkPadReportVersion;
        report.connected = 0;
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
        if (!m_requestCreated)
            return Status::InvalidEndpoint;

        ServiceNetwork();

        if (m_disconnectPending)
            return ReportDisconnect(outBuffer, bufferSizeInOut);

        if (m_socket < 0)
        {
            // Keep the poller's pacing while there is no network: no fd to poll() on.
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
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return Status::Timeout;

            // The socket is dead, typically after an interface change; rebind on the next check.
            if (FirstFailure())
                syscon::logger::LogError("NetworkPad: recv failed (errno %d), reopening the socket", errno);
            CloseSocket();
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
