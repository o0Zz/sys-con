#include "SwitchUSBInterface.h"
#include "SwitchUSBEndpoint.h"
#include "UsbHsLock.h"
#include "Log.h"
#include <cstring>

using namespace controllerlib;

namespace syscon
{
    // usb:hs wants a 0x1000-aligned transfer buffer; both control transfers copy into it under the USB lock.
    alignas(0x1000) static u8 controlTransferBuffer[0x1000];

    SwitchUSBInterface::SwitchUSBInterface(UsbHsInterface &interface)
        : m_interface(interface)
    {
    }

    SwitchUSBInterface::~SwitchUSBInterface()
    {
    }

    Status SwitchUSBInterface::Open()
    {
        UsbHsLock usb_lock;

        LogDebug("SwitchUSBInterface[%04x-%04x] Opening ...", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);

        Result rc = usbHsAcquireUsbIf(&m_session, &m_interface);
        if (R_FAILED(rc))
        {
            LogError("SwitchUSBInterface[%04x-%04x] Failed to acquire USB interface - Error: 0x%X (Module: 0x%X, Desc: 0x%X) !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, rc, R_MODULE(rc), R_DESCRIPTION(rc));
            return Status::UsbInterfaceAcquire;
        }

        for (size_t i = 0; i < MaxEndpoints; i++)
        {
            usb_endpoint_descriptor &epdesc = m_session.inf.inf.input_endpoint_descs[i];
            if (epdesc.bLength != 0)
            {
                LogDebug("SwitchUSBInterface[%04x-%04x] Input endpoint found 0x%x (Idx: %zu)", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, epdesc.bEndpointAddress, i);
                m_in_endpoints[i] = std::make_unique<SwitchUSBEndpoint>(m_session, epdesc);
            }
        }

        for (size_t i = 0; i < MaxEndpoints; i++)
        {
            usb_endpoint_descriptor &epdesc = m_session.inf.inf.output_endpoint_descs[i];
            if (epdesc.bLength != 0)
            {
                LogDebug("SwitchUSBInterface[%04x-%04x] Output endpoint found 0x%x (Idx: %zu)", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, epdesc.bEndpointAddress, i);
                m_out_endpoints[i] = std::make_unique<SwitchUSBEndpoint>(m_session, epdesc);
            }
        }

        return Status::Success;
    }

    void SwitchUSBInterface::Close()
    {
        LogDebug("SwitchUSBInterface[%04x-%04x] Closing...", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);

        UsbHsLock usb_lock;

        for (size_t i = 0; i < MaxEndpoints; i++)
        {
            if (m_in_endpoints[i])
                m_in_endpoints[i]->Close();
            if (m_out_endpoints[i])
                m_out_endpoints[i]->Close();
        }

        usbHsIfClose(&m_session);

        LogDebug("SwitchUSBInterface[%04x-%04x] Closed !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
    }

    Status SwitchUSBInterface::ControlTransferInput(u8 bmRequestType, u8 bmRequest, u16 wValue, u16 wIndex, void *buffer, u16 *wLength)
    {
        LogTrace("SwitchUSBInterface[%04x-%04x] ControlTransferInput (bmRequestType=0x%02X, bmRequest=0x%02X, wValue=0x%04X, wIndex=0x%04X, wLength=%d)...", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, bmRequestType, bmRequest, wValue, wIndex, *wLength);

        if (!(bmRequestType & USB_ENDPOINT_IN))
        {
            LogError("SwitchUSBInterface[%04x-%04x] ControlTransferInput: Trying to output data !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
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
            LogError("SwitchUSBInterface[%04x-%04x] ControlTransferInput: Failed to read data !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
            return Status::UnknownError;
        }

        if (!copied)
        {
            LogError("SwitchUSBInterface[%04x-%04x] ControlTransferInput: Invalid buffer size !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
            return Status::InvalidArgument;
        }

        *wLength = transferredSize;

        return Status::Success;
    }

    Status SwitchUSBInterface::ControlTransferOutput(u8 bmRequestType, u8 bmRequest, u16 wValue, u16 wIndex, const void *buffer, u16 wLength)
    {
        LogTrace("SwitchUSBInterface[%04x-%04x] ControlTransferOutput (bmRequestType=0x%02X, bmRequest=0x%02X, wValue=0x%04X, wIndex=0x%04X, wLength=%d)...", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct, bmRequestType, bmRequest, wValue, wIndex, wLength);

        u32 transferredSize = 0;

        if (bmRequestType & USB_ENDPOINT_IN)
        {
            LogError("SwitchUSBInterface[%04x-%04x] ControlTransferOutput Trying to read data !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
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
            LogError("SwitchUSBInterface[%04x-%04x] ControlTransferOutput: Failed to send data !", m_interface.device_desc.idVendor, m_interface.device_desc.idProduct);
            return Status::UnknownError;
        }

        return Status::Success;
    }

    IUSBEndpoint *SwitchUSBInterface::GetEndpoint(IUSBEndpoint::Direction direction, uint8_t index)
    {
        if (index >= MaxEndpoints)
            return NULL;

        if (direction == IUSBEndpoint::Direction::In)
            return m_in_endpoints[index].get();
        else
            return m_out_endpoints[index].get();
    }
} // namespace syscon
