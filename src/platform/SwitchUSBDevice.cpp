#include "SwitchUSBDevice.h"

using namespace controllerlib;

namespace syscon
{
    SwitchUSBDevice::SwitchUSBDevice(UsbHsInterface interfaces[], int size)
    {
        if (size > 0)
        {
            m_vendor_id = interfaces[0].device_desc.idVendor;
            m_product_id = interfaces[0].device_desc.idProduct;
        }

        for (int i = 0; i < size; i++)
            m_interfaces.push_back(std::make_unique<SwitchUSBInterface>(interfaces[i]));
    }

    SwitchUSBDevice::~SwitchUSBDevice()
    {
    }

    Status SwitchUSBDevice::Open()
    {
        if (m_interfaces.size() == 0)
            return Status::NoInterfaces;

        return Status::Success;
    }

    void SwitchUSBDevice::Close()
    {
        for (auto &&interface : m_interfaces)
        {
            interface->Close();
        }
    }
} // namespace syscon
