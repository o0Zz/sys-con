#pragma once
#include <switch.h>
#include "controllerlib/IUSBDevice.h"

namespace syscon
{
    class GamepadHandler;

    // One plugged device as ControllerRegistry keeps it: a gamepad (GamepadHandler)
    // or a keyboard or mouse (KeyboardMouseHandler).
    class DeviceHandler
    {
        bool m_removable = true;

    public:
        virtual ~DeviceHandler() = default;

        virtual Result Start() = 0;
        virtual controllerlib::IUSBDevice *GetDevice() = 0;

        // Built without RTTI: the one downcast ControllerRegistry needs.
        virtual GamepadHandler *AsGamepad() { return nullptr; }

        // A device that did not come from USB has no usbHs interface to be found among the plugged
        // ones, so ControllerRegistry::RemoveUnplugged() must leave it alone.
        inline void SetRemovable(bool removable) { m_removable = removable; }
        inline bool IsRemovable() const { return m_removable; }
    };
} // namespace syscon
