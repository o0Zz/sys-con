#pragma once
#include <switch.h>
#include "controllerlib/IUSBDevice.h"
#include "controllerlib/IUSBInterface.h"
#include "controllerlib/IUSBEndpoint.h"
#include <memory>

/*
    A UDP socket dressed up as a USB device, so a software-driven controller reaches the
    console through exactly the same path a real one does.

    NetworkController (src/controllerlib/include/controllerlib/drivers/NetworkController.h) decodes the datagrams,
    and it is an ordinary BaseController: it wants an IUSBDevice with one IN endpoint it can
    Read() from. Satisfying that interface here, rather than special-casing the pipeline, is what
    keeps UsbDiscovery, ControllerRegistry and both virtual-pad handlers untouched -- and means
    the network pad exercises the real mapping, deadzone and combo code rather than a shortcut
    around it.

    The endpoint keeps a nifm request submitted and binds its socket only while the request is
    Available; when the network goes away the socket is closed and the pad reported unplugged,
    and both come back on their own once the network does. Read with a bounded timeout.
*/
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

    class UdpEndpoint : public controllerlib::IUSBEndpoint
    {
    public:
        explicit UdpEndpoint(uint16_t port);
        ~UdpEndpoint() override;

        controllerlib::Status Open(int maxPacketSize = 0) override;
        void Close() override;

        /// Input-only: the sender gets nothing back, so this always fails.
        controllerlib::Status Write(const uint8_t *inBuffer, size_t bufferSize) override;

        /*
            One datagram, or Status::Timeout.

            aTimeoutUs == 0 must return promptly: BaseController::ReadNextBuffer sweeps with a
            zero timeout before it blocks, and ReadEndpointLatest drains with one in a loop.
            A blocking call here would stall the polling thread instead of pacing it.
        */
        controllerlib::Status Read(uint8_t *outBuffer, size_t *bufferSizeInOut, uint64_t aTimeoutUs) override;

        controllerlib::IUSBEndpoint::Direction GetDirection() override;
        controllerlib::IUSBEndpoint::EndpointDescriptor *GetDescriptor() override;

    private:
        void ServiceNetwork();
        void BindSocket();
        void CloseSocket();
        bool FirstFailure();
        controllerlib::Status ReportDisconnect(uint8_t *outBuffer, size_t *bufferSizeInOut);

        uint16_t m_port;
        int m_socket = -1;
        NifmRequest m_request{};
        bool m_request_created = false;
        bool m_disconnect_pending = false;
        bool m_failure_logged = false;
        u64 m_next_check = 0;
        controllerlib::IUSBEndpoint::EndpointDescriptor m_descriptor{};
    };

    class UdpInterface : public controllerlib::IUSBInterface
    {
    public:
        explicit UdpInterface(uint16_t port);
        ~UdpInterface() override;

        controllerlib::Status Open() override;
        void Close() override;

        // There is no device to talk to, so the control pipe does not exist.
        controllerlib::Status ControlTransferInput(uint8_t bmRequestType, uint8_t bmRequest, uint16_t wValue, uint16_t wIndex, void *buffer, uint16_t *wLength) override;
        controllerlib::Status ControlTransferOutput(uint8_t bmRequestType, uint8_t bmRequest, uint16_t wValue, uint16_t wIndex, const void *buffer, uint16_t wLength) override;

        controllerlib::IUSBEndpoint *GetEndpoint(controllerlib::IUSBEndpoint::Direction direction, uint8_t index) override;
        controllerlib::IUSBInterface::InterfaceDescriptor *GetDescriptor() override;


    private:
        std::unique_ptr<UdpEndpoint> m_in_endpoint;
        controllerlib::IUSBInterface::InterfaceDescriptor m_descriptor{};
    };

    class UdpDevice : public controllerlib::IUSBDevice
    {
    public:
        /*
            Not a real vendor id. It only has to be stable, and not collide with a real device,
            so the pad picks up [ffff-0001] from config.ini the way any controller picks up its
            own section.
        */
        static constexpr uint16_t VendorId = 0xFFFF;
        static constexpr uint16_t ProductId = 0x0001;

        explicit UdpDevice(uint16_t port);
        ~UdpDevice() override;

        controllerlib::Status Open() override;
        void Close() override;
    };
} // namespace syscon
