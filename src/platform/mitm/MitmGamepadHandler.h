#pragma once

#include "GamepadHandler.h"
#include "HidSharedMemoryManager.h"

namespace syscon
{
    class MitmGamepadHandler : public GamepadHandler
    {
    private:
        // Null for a sideways Joy-Con, which has neither motion nor rumble here.
        std::array<std::shared_ptr<HidSharedMemoryController>, controllerlib::MaxControllerInputs> m_controllers;
        std::array<controllerlib::RumbleValue, controllerlib::MaxControllerInputs> m_last_rumble{};

        // The hiddbg device behind each input: the pad every client sees, through the real hid.
        std::array<HiddbgHdlsHandle, controllerlib::MaxControllerInputs> m_hdls_handles{};
        std::array<HiddbgHdlsState, controllerlib::MaxControllerInputs> m_hdls_states{};

    protected:
        bool IsControllerAttached(uint16_t input_idx) override;
        Result DetachController(uint16_t input_idx) override;
        Result AttachController(uint16_t input_idx) override;
        Result UpdateControllerState(const PadState &state, uint16_t input_idx) override;

    public:
        MitmGamepadHandler(std::unique_ptr<controllerlib::IController> &&controller, const PadStyle &style, int32_t polling_timeout_ms, int8_t thread_priority);
        ~MitmGamepadHandler() override;

        Result Start() override;

        // Drains the vibration the MITM stored for our npad slots into the driver.
        Result UpdateOutput() override;

    private:
        void ReleaseController(uint16_t input_idx);
        Result PublishInitialState(uint16_t input_idx);
    };
} // namespace syscon
