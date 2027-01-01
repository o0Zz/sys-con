#pragma once
#include <switch.h>
#include "controllerlib/IController.h"
#include "PadState.h"
#include "PadStyle.h"
#include "DeviceHandler.h"
#include "HdlsSession.h"
#include "HidSharedMemoryManager.h"
#include "Thread.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>

namespace syscon
{
    struct GamepadInput
    {
        bool reattach = false;
        bool connected = false;
        // What the next attach creates: the configured type, or a Joy-Con picked by the re-attach chord.
        ControllerType attach_type = ControllerType::Pro;
    };

    /*
        One USB controller as hiddbg virtual pads, one per input. In mitm mode each pad also claims
        the npad the console gave it, so the MITM can fill in its motion and answer its vibration.
    */
    class GamepadHandler final : public DeviceHandler
    {
    public:
        // thread_priority (0x00~0x3F); 0x2C is the usual priority of the main thread, 0x3B is a special priority on cores 0..2 that enables preemptive multithreading (0x3F on core 3).
        GamepadHandler(std::unique_ptr<controllerlib::IController> &&controller, const PadStyle &style, bool mitm, const HdlsSession &hdls, int8_t thread_priority);
        ~GamepadHandler() override;

        Result Start() override;

        static void ConvertAxisToSwitchAxis(float x, float y, int32_t *x_out, int32_t *y_out);
        static void ConvertMotionToSwitchMotion(const controllerlib::NormalizedMotion &motion, HidVector *acceleration, HidVector *angular_velocity);
        static u8 ControllerTypeToDeviceType(ControllerType type);

        inline controllerlib::IController *GetController() { return m_controller.get(); }
        controllerlib::IUSBDevice *GetDevice() override { return m_controller->GetDevice(); }
        GamepadHandler *AsGamepad() override { return this; }

        // Takes effect before the next input read, on the input thread; safe from any thread.
        void QueueMapping(const controllerlib::ControllerConfig &config);

    private:
        void OnRun();
        void Stop();
        void ApplyPendingMapping();

        controllerlib::Status UpdateInput(uint32_t timeout_us);
        // Drains the vibration the MITM stored for our npad slots into the driver.
        void UpdateOutput();
        // Shows each input's player number on a controller that has LEDs for it.
        void UpdatePlayerLeds();

        bool IsControllerAttached(uint16_t input_idx);
        Result AttachController(uint16_t input_idx);
        void ReleaseController(uint16_t input_idx);
        Result ClaimNpad(uint16_t input_idx, u32 npad_mask_before);
        Result PublishInitialState(uint16_t input_idx);
        Result UpdateControllerState(const PadState &state, uint16_t input_idx);

        // Describes the pad to hiddbg as whatever the input is about to be attached as.
        void BuildHdlsDeviceInfo(HiddbgHdlsDeviceInfo *deviceInfo, uint16_t input_idx);

        GamepadInput m_inputs[controllerlib::MaxControllerInputs];
        std::unique_ptr<controllerlib::IController> m_controller;
        const PadStyle m_style;
        const bool m_mitm;
        const HdlsSession &m_hdls;
        Thread m_thread;

        HiddbgHdlsHandle m_hdls_handles[controllerlib::MaxControllerInputs]{};
        HiddbgHdlsState m_hdls_states[controllerlib::MaxControllerInputs]{};

        // mitm mode only. Null for a sideways Joy-Con, which has neither motion nor rumble there.
        std::shared_ptr<HidSharedMemoryController> m_npads[controllerlib::MaxControllerInputs];
        // What the pad was last told, whether or not it still has a slot.
        controllerlib::RumbleValue m_last_rumble[controllerlib::MaxControllerInputs]{};

        // The player each input's LEDs show; empty until one is set.
        std::optional<uint8_t> m_led_players[controllerlib::MaxControllerInputs];
        u64 m_led_check_tick = 0;
        // 520 bytes, kept off the input thread's stack.
        HiddbgHdlsNpadAssignment m_npad_assignment{};

        // Handed from the caller of QueueMapping to the input thread, the only one that reads the mapping.
        std::mutex m_mapping_mutex;
        controllerlib::ControllerConfig m_pending_mapping;
        std::atomic<bool> m_mapping_pending{false};
    };
} // namespace syscon
