#include "UsbInterface.h"
#include "UsbEndpoint.h"
#include "UsbHsLock.h"
#include "Log.h"
#include <cstring>

using namespace controllerlib;

namespace syscon
{
    // usb:hs wants a 0x1000-aligned transfer buffer; both control transfers copy into it under the USB lock.
    alignas(0x1000) static u8 controlTransferBuffer[0x1000];

    UsbInterface::UsbInterface(UsbHsInterface &interface)
        : m_interface(interface)
    {
    }

    UsbInterface::~UsbInterface()
    {
    }

    Status UsbInterface::Acquire()
    {
        if (usbHsIfIsActive(&m_session))
            return Status::Success;

        UsbHsLock usb_lock;

        Result rc = usbHsAcquireUsbIf(&m_session, &m_interface);
        if (R_FAILED(rc))
        {
            LogError("UsbInterface[%04x-%04x] Failed to acquire USB interface - Error: 0x%X (Module: 0x%X, Desc: 0x%X) !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, rc, R_MODULE(rc), R_DESCRIPTION(rc));
            return Status::UsbInterfaceAcquire;
        }

        return Status::Success;
    }

    Status UsbInterface::Open()
    {
        UsbHsLock usb_lock;

        LogDebug("UsbInterface[%04x-%04x] Opening ...", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);

        const Status status = Acquire();
        if (status != Status::Success)
            return status;

        for (size_t i = 0; i < MaxEndpoints; i++)
        {
            usb_endpoint_descriptor &epdesc = m_session.inf.inf.input_endpoint_descs[i];
            if (epdesc.bLength != 0)
            {
                LogDebug("UsbInterface[%04x-%04x] Input endpoint found 0x%x (Idx: %zu)", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, epdesc.bEndpointAddress, i);
                m_in_endpoints[i] = std::make_unique<UsbEndpoint>(m_session, epdesc);
            }
        }

        for (size_t i = 0; i < MaxEndpoints; i++)
        {
            usb_endpoint_descriptor &epdesc = m_session.inf.inf.output_endpoint_descs[i];
            if (epdesc.bLength != 0)
            {
                LogDebug("UsbInterface[%04x-%04x] Output endpoint found 0x%x (Idx: %zu)", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, epdesc.bEndpointAddress, i);
                m_out_endpoints[i] = std::make_unique<UsbEndpoint>(m_session, epdesc);
            }
        }

        return Status::Success;
    }

    void UsbInterface::Close()
    {
        LogDebug("UsbInterface[%04x-%04x] Closing...", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);

        UsbHsLock usb_lock;

        for (size_t i = 0; i < MaxEndpoints; i++)
        {
            if (m_in_endpoints[i])
                m_in_endpoints[i]->Close();
            if (m_out_endpoints[i])
                m_out_endpoints[i]->Close();
        }

        // usbHsIfClose sends a close request even on a session that was never acquired: a device
        // closes every interface, including the ones its driver never opened.
        if (usbHsIfIsActive(&m_session))
            usbHsIfClose(&m_session);

        LogDebug("UsbInterface[%04x-%04x] Closed !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
    }

    Status UsbInterface::ControlTransferInput(u8 bmRequestType, u8 bmRequest, u16 wValue, u16 wIndex, void *buffer, u16 *wLength)
    {
        LogTrace("UsbInterface[%04x-%04x] ControlTransferInput (bmRequestType=0x%02X, bmRequest=0x%02X, wValue=0x%04X, wIndex=0x%04X, wLength=%d)...", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, bmRequestType, bmRequest, wValue, wIndex, *wLength);

        if (!(bmRequestType & USB_ENDPOINT_IN))
        {
            LogError("UsbInterface[%04x-%04x] ControlTransferInput: Trying to output data !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
            return Status::InvalidArgument;
        }

        u32 transferredSize = 0;
        Result rc;
        bool copied = false;

        {
            UsbHsLock usb_lock;

            rc = usbHsIfCtrlXfer(&m_session, bmRequestType, bmRequest, wValue, wIndex, *wLength, controlTransferBuffer, &transferredSize);
            if (R_SUCCEEDED(rc) && buffer != NULL && *wLength >= transferredSize)
            {
                memcpy(buffer, controlTransferBuffer, transferredSize);
                copied = true;
            }
        }

        if (R_FAILED(rc))
        {
            LogError("UsbInterface[%04x-%04x] ControlTransferInput: Failed to read data !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
            return Status::UnknownError;
        }

        if (!copied)
        {
            LogError("UsbInterface[%04x-%04x] ControlTransferInput: Invalid buffer size !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
            return Status::InvalidArgument;
        }

        *wLength = transferredSize;

        return Status::Success;
    }

    Status UsbInterface::ControlTransferOutput(u8 bmRequestType, u8 bmRequest, u16 wValue, u16 wIndex, const void *buffer, u16 wLength)
    {
        LogTrace("UsbInterface[%04x-%04x] ControlTransferOutput (bmRequestType=0x%02X, bmRequest=0x%02X, wValue=0x%04X, wIndex=0x%04X, wLength=%d)...", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, bmRequestType, bmRequest, wValue, wIndex, wLength);

        u32 transferredSize = 0;

        if (bmRequestType & USB_ENDPOINT_IN)
        {
            LogError("UsbInterface[%04x-%04x] ControlTransferOutput Trying to read data !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
            return Status::InvalidArgument;
        }

        Result rc;

        {
            UsbHsLock usb_lock;

            if (buffer != NULL && wLength > 0)
                memcpy(controlTransferBuffer, buffer, wLength);

            rc = usbHsIfCtrlXfer(&m_session, bmRequestType, bmRequest, wValue, wIndex, wLength, controlTransferBuffer, &transferredSize);
        }

        if (R_FAILED(rc))
        {
            LogError("UsbInterface[%04x-%04x] ControlTransferOutput: Failed to send data !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
            return Status::UnknownError;
        }

        return Status::Success;
    }

    IUSBEndpoint *UsbInterface::GetEndpoint(IUSBEndpoint::Direction direction, uint8_t index)
    {
        if (index >= MaxEndpoints)
            return NULL;

        if (direction == IUSBEndpoint::Direction::In)
            return m_in_endpoints[index].get();
        else
            return m_out_endpoints[index].get();
    }
} // namespace syscon
