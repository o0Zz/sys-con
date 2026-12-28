#pragma once
#include <switch.h>
#include "controllerlib/IController.h"
#include "PadState.h"
#include "PadStyle.h"
#include "DeviceHandler.h"
#include "Thread.h"
#include <atomic>
#include <memory>
#include <mutex>

namespace syscon
{
    struct GamepadInput
    {
        bool reattach = false;
        bool connected = false;
        // What the next attach creates: the configured type, or a Joy-Con picked by the re-attach chord.
        ControllerType attach_type = ControllerType::Pro;
    };

    // Base class for HdlsGamepadHandler (hiddbg) and MitmGamepadHandler (mitm).
    class GamepadHandler : public DeviceHandler
    {
    protected:
        GamepadInput m_inputs[controllerlib::MaxControllerInputs];
        std::unique_ptr<controllerlib::IController> m_controller;
        const PadStyle m_style;
        int32_t m_polling_timeout_ms;
        Thread m_thread;

        // Handed from the caller of QueueMapping to the input thread, the only one that reads the mapping.
        std::mutex m_mapping_mutex;
        controllerlib::ControllerConfig m_pending_mapping;
        std::atomic<bool> m_mapping_pending{false};
        void ApplyPendingMapping();

        // Describes the pad to hiddbg as whatever the input is about to be attached as. Both
        // handlers create their devices through it.
        void BuildHdlsDeviceInfo(HiddbgHdlsDeviceInfo *deviceInfo, uint16_t input_idx);
        bool IsAttachingAsJoyCon(uint16_t input_idx) const { return IsJoyCon(m_inputs[input_idx].attach_type); }

        virtual bool IsControllerAttached(uint16_t input_idx) = 0;
        virtual Result UpdateControllerState(const PadState &state, uint16_t input_idx) = 0;
        virtual Result AttachController(uint16_t input_idx) = 0;
        virtual Result DetachController(uint16_t input_idx) = 0;

        void OnRun();
        Result StartThread();

    public:
        // thread_priority (0x00~0x3F); 0x2C is the usual priority of the main thread, 0x3B is a special priority on cores 0..2 that enables preemptive multithreading (0x3F on core 3).
        GamepadHandler(std::unique_ptr<controllerlib::IController> &&controller, const PadStyle &style, int32_t polling_timeout_ms, int8_t thread_priority = 0x30);
        ~GamepadHandler() override;

        Result Start() override;
        virtual void Stop();

        // Called in a loop by the input thread.
        virtual controllerlib::Status UpdateInput(uint32_t timeout_us);
        virtual Result UpdateOutput();

        static void ConvertAxisToSwitchAxis(float x, float y, int32_t *x_out, int32_t *y_out);
        static void ConvertMotionToSwitchMotion(const controllerlib::NormalizedMotion &motion, HidVector *acceleration, HidVector *angular_velocity);
        static u8 ControllerTypeToDeviceType(ControllerType type);

        inline controllerlib::IController *GetController() { return m_controller.get(); }
        controllerlib::IUSBDevice *GetDevice() override { return m_controller->GetDevice(); }
        GamepadHandler *AsGamepad() override { return this; }

        // Takes effect before the next input read, on the input thread; safe from any thread.
        void QueueMapping(const controllerlib::ControllerConfig &config);
    };
} // namespace syscon
