#pragma once
#include <switch.h>
#include "controllerlib/IUSBEndpoint.h"
#include "PageAligned.h"
#include <memory>

namespace syscon
{
    class UsbEndpoint : public controllerlib::IUSBEndpoint
    {
    private:
        UsbHsClientEpSession m_endpoint_session{};
        UsbHsClientIfSession *m_interface_session;
        usb_endpoint_descriptor *m_descriptor;
        u32 m_read_xfer_id = 0;
        u32 m_read_size = 0;
        // IN endpoints only: a posted read stays in flight outside the USB lock.
        std::unique_ptr<PageAligned<0x1000>> m_read_buffer;
        // OUT endpoints only, allocated on the first write: a timed out write outlives its call.
        std::unique_ptr<PageAligned<0x1000>> m_write_buffer;
        bool m_write_pending = false;

        controllerlib::Status PostRead();
        controllerlib::Status PostWrite(const uint8_t *inBuffer, size_t bufferSize);
        controllerlib::Status FinishWrite(u64 timeout_ns);

    public:
        UsbEndpoint(UsbHsClientIfSession &if_session, usb_endpoint_descriptor &desc);
        ~UsbEndpoint();

        virtual controllerlib::Status Open(int maxPacketSize = 0) override;
        virtual void Close() override;
        virtual controllerlib::Status Write(const uint8_t *inBuffer, size_t bufferSize) override;
        virtual controllerlib::Status WriteNoWait(const uint8_t *inBuffer, size_t bufferSize) override;
        virtual controllerlib::Status Read(uint8_t *outBuffer, size_t *bufferSizeInOut, u64 aTimeoutUs) override;
        virtual controllerlib::IUSBEndpoint::Direction GetDirection() override;
        virtual controllerlib::IUSBEndpoint::EndpointDescriptor *GetDescriptor() override;
    };
} // namespace syscon
