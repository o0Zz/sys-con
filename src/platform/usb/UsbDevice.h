#pragma once
#include <switch.h>
#include "controllerlib/IUSBDevice.h"
#include "UsbInterface.h"

namespace syscon
{
    class UsbDevice : public controllerlib::IUSBDevice
    {
    public:
        ~UsbDevice();

        UsbDevice(UsbHsInterface interfaces[], int length);

        // There are no devices to open on the switch, so instead this returns success if there are any interfaces
        virtual controllerlib::Status Open() override;
        virtual void Close() override;

        // UsbInterface::Acquire on every interface, in order; stops at the first one refused.
        controllerlib::Status Acquire();
    };
} // namespace syscon
