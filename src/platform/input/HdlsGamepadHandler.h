#pragma once

#include <switch.h>
#include "controllerlib/IController.h"
#include "GamepadHandler.h"
#include "MotionIntegrator.h"

namespace syscon
{
    // Virtual pads through hiddbg's HDLS (HID Device List Setting) API, firmware 7.0.0+.

    struct HdlsDevice
    {
        HiddbgHdlsHandle handle{};
        HiddbgHdlsDeviceInfo info{};
        HiddbgHdlsState state{};
        MotionIntegrator motion{};
        u64 last_motion_tick = 0;
    };

    class HdlsGamepadHandler : public GamepadHandler
    {
    private:
        HdlsDevice m_devices[controllerlib::MaxControllerInputs];

    protected:
        bool IsControllerAttached(uint16_t input_idx) override;
        Result DetachController(uint16_t input_idx) override;
        Result AttachController(uint16_t input_idx) override;
        Result UpdateControllerState(const PadState &state, uint16_t input_idx) override;

    public:
        HdlsGamepadHandler(std::unique_ptr<controllerlib::IController> &&controller, const PadStyle &style, int32_t polling_timeout_ms, int8_t thread_priority);
        ~HdlsGamepadHandler() override;

        Result Start() override;
    };
} // namespace syscon
