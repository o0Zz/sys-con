#include "UsbDevice.h"

using namespace controllerlib;

namespace syscon
{
    UsbDevice::UsbDevice(UsbHsInterface interfaces[], int size)
    {
        if (size > 0)
        {
            m_vendor_id = interfaces[0].device_desc.idVendor;
            m_product_id = interfaces[0].device_desc.idProduct;
        }

        for (int i = 0; i < size; i++)
            m_interfaces.push_back(std::make_unique<UsbInterface>(interfaces[i]));
    }

    UsbDevice::~UsbDevice()
    {
    }

    Status UsbDevice::Open()
    {
        if (m_interfaces.size() == 0)
            return Status::NoInterfaces;

        return Status::Success;
    }

    Status UsbDevice::Acquire()
    {
        for (auto &&interface : m_interfaces)
        {
            const Status status = static_cast<UsbInterface *>(interface.get())->Acquire();
            if (status != Status::Success)
                return status;
        }
        return Status::Success;
    }

    void UsbDevice::Close()
    {
        for (auto &&interface : m_interfaces)
        {
            interface->Close();
        }
    }
} // namespace syscon
