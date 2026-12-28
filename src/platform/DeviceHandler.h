#pragma once
#include <switch.h>
#include "IUSBDevice.h"

class SwitchVirtualGamepadHandler;

// One plugged device as ControllerRegistry keeps it: a gamepad (SwitchVirtualGamepadHandler)
// or a keyboard or mouse (SwitchKeyboardMouseHandler).
class SwitchDeviceHandler
{
    bool m_removable = true;

public:
    virtual ~SwitchDeviceHandler() = default;

    virtual Result Initialize() = 0;
    virtual controllerlib::IUSBDevice *GetDevice() = 0;

    // Built without RTTI: the one downcast ControllerRegistry needs.
    virtual SwitchVirtualGamepadHandler *AsGamepad() { return nullptr; }

    // A device that did not come from USB has no usbHs interface to be found among the plugged
    // ones, so ControllerRegistry::RemoveUnplugged() must leave it alone.
    inline void SetRemovable(bool removable) { m_removable = removable; }
    inline bool IsRemovable() const { return m_removable; }
};
