#include "UsbEndpoint.h"
#include "UsbHsLock.h"
#include "Log.h"
#include <algorithm>
#include <cstring>

using namespace controllerlib;

namespace syscon
{
    namespace
    {
        // A command write takes about a millisecond.
        constexpr u64 WriteTimeoutNs = 1'000'000'000;
    } // namespace

    UsbEndpoint::UsbEndpoint(UsbHsClientIfSession &if_session, usb_endpoint_descriptor &desc)
        : m_interface_session(&if_session),
          m_descriptor(&desc)
    {
        if (desc.bEndpointAddress & USB_ENDPOINT_IN)
            m_read_buffer = std::make_unique<PageAligned<0x1000>>();
    }

    UsbEndpoint::~UsbEndpoint()
    {
    }

    Status UsbEndpoint::Open(int maxPacketSize)
    {
        maxPacketSize = maxPacketSize != 0 ? maxPacketSize : m_descriptor->wMaxPacketSize;

        LogDebug("UsbEndpoint[0x%02X] Opening (Pkt size: %d)...", m_descriptor->bEndpointAddress, maxPacketSize);

        Result rc;
        {
            UsbHsLock usb_lock;
            rc = usbHsIfOpenUsbEp(m_interface_session, &m_endpoint_session, 1, maxPacketSize, m_descriptor);
        }

        if (R_FAILED(rc))
        {
            LogError("UsbEndpoint[0x%02X] Failed to open: 0x%08X (Module: 0x%X, Desc: 0x%X)", m_descriptor->bEndpointAddress, rc, R_MODULE(rc), R_DESCRIPTION(rc));
            return Status::UsbEndpointOpen;
        }

        LogDebug("UsbEndpoint[0x%02X] Successfully opened !", m_descriptor->bEndpointAddress);

        if (GetDirection() == Direction::Out)
            return Status::Success;

        m_read_size = std::min<u32>(maxPacketSize, sizeof(m_read_buffer->buffer));

        /* usb:hs must already hold a transfer on an interrupt IN endpoint when the device first
           talks on it, otherwise its first report (an Xbox 360 LED ack, the GC adapter's first
           frame, a pad already streaming at enumeration) wedges the endpoint for 30-60 s. */
        return PostRead();
    }

    Status UsbEndpoint::PostRead()
    {
        Result rc;
        {
            UsbHsLock usb_lock;
            rc = usbHsEpPostBufferAsync(&m_endpoint_session, m_read_buffer->buffer, m_read_size, 0, &m_read_xfer_id);
        }

        if (R_FAILED(rc))
        {
            LogError("UsbEndpoint[0x%02X] Read post failed: 0x%08X", m_descriptor->bEndpointAddress, rc);
            return Status::ReadFailed;
        }

        return Status::Success;
    }

    void UsbEndpoint::Close()
    {
        UsbHsLock usb_lock;

        usbHsEpClose(&m_endpoint_session);
    }

    /*
        The wait is bounded and outside the USB lock: usbHsEpPostBuffer waits forever, and under
        the lock one transfer that did not finish (an Xbox One pad's first command, for 33 s)
        stopped every other controller for as long.
    */
    Status UsbEndpoint::Write(const uint8_t *inBuffer, size_t bufferSize)
    {
        Status status = PostWrite(inBuffer, bufferSize);
        if (status != Status::Success)
            return status;

        status = FinishWrite(WriteTimeoutNs);
        if (status != Status::Success)
            return status;

        /* bInterval pacing belongs to this endpoint: sleeping under the global USB lock stalls every
           other controller's polling thread for the whole interval. */
        svcSleepThread(m_descriptor->bInterval * 1000000);

        return Status::Success;
    }

    Status UsbEndpoint::WriteNoWait(const uint8_t *inBuffer, size_t bufferSize)
    {
        return PostWrite(inBuffer, bufferSize);
    }

    Status UsbEndpoint::PostWrite(const uint8_t *inBuffer, size_t bufferSize)
    {
        if (GetDirection() == Direction::In)
        {
            LogError("UsbEndpoint[0x%02X] Trying to write an INPUT endpoint!", m_descriptor->bEndpointAddress);
            return Status::InvalidArgument;
        }

        if (bufferSize > sizeof(PageAligned<0x1000>::buffer))
        {
            LogError("UsbEndpoint[0x%02X] Write of %d bytes exceeds the %d-byte transfer buffer", m_descriptor->bEndpointAddress, static_cast<int>(bufferSize), static_cast<int>(sizeof(PageAligned<0x1000>::buffer)));
            return Status::InvalidArgument;
        }

        // One transfer in flight per endpoint: a write left pending by a timeout has to finish first.
        if (m_write_pending && FinishWrite(0) == Status::Timeout)
            return Status::Timeout;

        LogTrace("UsbEndpoint[0x%02X] Write %zu bytes", m_descriptor->bEndpointAddress, bufferSize);
        LogBuffer(LogLevel::Trace, inBuffer, bufferSize);

        if (!m_write_buffer)
            m_write_buffer = std::make_unique<PageAligned<0x1000>>();
        memcpy(m_write_buffer->buffer, inBuffer, bufferSize);

        u32 xfer_id = 0;
        Result rc;
        {
            UsbHsLock usb_lock;
            rc = usbHsEpPostBufferAsync(&m_endpoint_session, m_write_buffer->buffer, bufferSize, 0, &xfer_id);
        }

        if (R_FAILED(rc))
        {
            LogError("UsbEndpoint[0x%02X] Write post failed: 0x%08X (Module: 0x%X, Desc: 0x%X)", m_descriptor->bEndpointAddress, rc, R_MODULE(rc), R_DESCRIPTION(rc));
            return Status::WriteFailed;
        }

        m_write_pending = true;
        return Status::Success;
    }

    Status UsbEndpoint::FinishWrite(u64 timeout_ns)
    {
        Event *event = usbHsEpGetXferEvent(&m_endpoint_session);
        if (R_FAILED(eventWait(event, timeout_ns)))
        {
            if (timeout_ns != 0)
                LogError("UsbEndpoint[0x%02X] Write not finished after %d ms, left pending", m_descriptor->bEndpointAddress, static_cast<int>(timeout_ns / 1000000));
            return Status::Timeout;
        }

        eventClear(event);
        m_write_pending = false;

        UsbHsXferReport report{};
        u32 count = 0;
        Result rc;
        {
            UsbHsLock usb_lock;
            rc = usbHsEpGetXferReport(&m_endpoint_session, &report, 1, &count);
        }

        if (R_SUCCEEDED(rc) && count == 0)
            rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
        if (R_SUCCEEDED(rc))
            rc = report.res;

        if (R_FAILED(rc))
        {
            LogError("UsbEndpoint[0x%02X] Write failed: 0x%08X (Module: 0x%X, Desc: 0x%X)", m_descriptor->bEndpointAddress, rc, R_MODULE(rc), R_DESCRIPTION(rc));
            return Status::WriteFailed;
        }

        return Status::Success;
    }

    Status UsbEndpoint::Read(uint8_t *outBuffer, size_t *bufferSizeInOut, u64 aTimeoutUs)
    {
        if (GetDirection() == Direction::Out)
        {
            LogError("UsbEndpoint[0x%02X] Trying to read an OUTPUT endpoint!", m_descriptor->bEndpointAddress);
            return Status::InvalidArgument;
        }

        u32 count = 0;
        UsbHsXferReport report;
        u32 tmpXcferId = 0;
        Result rc;

        if (m_read_xfer_id == 0)
        {
            Status postStatus = PostRead();
            if (postStatus != Status::Success)
                return postStatus;
        }

        /* eventWait/eventClear are syscalls on the endpoint's own event, not usbHs IPC. Holding the
           global USB lock across the wait would pin it for the whole polling timeout and starve every
           other controller and the discovery thread. */
        if (R_FAILED(eventWait(usbHsEpGetXferEvent(&m_endpoint_session), aTimeoutUs * 1000)))
            return Status::Timeout;

        eventClear(usbHsEpGetXferEvent(&m_endpoint_session));

        tmpXcferId = m_read_xfer_id;
        m_read_xfer_id = 0;

        memset(&report, 0, sizeof(report));
        size_t copySize = 0;
        {
            UsbHsLock usb_lock;
            rc = usbHsEpGetXferReport(&m_endpoint_session, &report, 1, &count);
            if (R_SUCCEEDED(rc) && (count > 0) && (tmpXcferId == report.xferId) && R_SUCCEEDED(report.res))
            {
                copySize = std::min<size_t>(report.transferredSize, *bufferSizeInOut);
                memcpy(outBuffer, m_read_buffer->buffer, copySize);
            }
        }

        if (R_FAILED(rc))
        {
            LogError("UsbEndpoint[0x%02X] Read report failed: 0x%08X", m_descriptor->bEndpointAddress, rc);
            return Status::ReadFailed;
        }

        if ((count <= 0) || (tmpXcferId != report.xferId))
        {
            LogTrace("UsbEndpoint[0x%02X] Read no report (Count: %d, xferId %d/%d)", m_descriptor->bEndpointAddress, count, tmpXcferId, report.xferId);
            return Status::NoDataAvailable;
        }

        if (R_FAILED(report.res))
        {
            LogError("UsbEndpoint[0x%02X] Read transfer failed: 0x%08X", m_descriptor->bEndpointAddress, report.res);
            return Status::ReadFailed;
        }

        *bufferSizeInOut = copySize;

        if (copySize == 0)
            return Status::NoDataAvailable;

        LogTrace("UsbEndpoint[0x%02X] Read %zu bytes", m_descriptor->bEndpointAddress, *bufferSizeInOut);
        LogBuffer(LogLevel::Trace, outBuffer, *bufferSizeInOut);

        return Status::Success;
    }

    IUSBEndpoint::Direction UsbEndpoint::GetDirection()
    {
        return ((m_descriptor->bEndpointAddress & USB_ENDPOINT_IN) ? Direction::In : Direction::Out);
    }

    IUSBEndpoint::EndpointDescriptor *UsbEndpoint::GetDescriptor()
    {
        return reinterpret_cast<IUSBEndpoint::EndpointDescriptor *>(m_descriptor);
    }
} // namespace syscon
