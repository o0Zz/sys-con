#pragma once
#include <switch.h>
#include "IController.h"
#include "SwitchPadState.h"
#include "SwitchDeviceHandler.h"
#include "PageAligned.h"
#include <atomic>
#include <memory>
#include <mutex>

class SwitchVirtualGamepadHandlerData
{

public:
    bool m_reattach_controller = false;
    bool m_is_connected = false;
    // What the next attach creates: the configured type, or a Joy-Con picked by the re-attach chord.
    controllerlib::ControllerType m_attach_type = controllerlib::ControllerType_Pro;
};

// Base class for SwitchHDLHandler (hiddbg) and SwitchMITMHandler (mitm).
class SwitchVirtualGamepadHandler : public SwitchDeviceHandler
{
    friend void SwitchVirtualGamepadHandlerThreadFunc(void *arg);

protected:
    SwitchVirtualGamepadHandlerData m_controllerData[CONTROLLER_MAX_INPUTS];

protected:
    std::unique_ptr<controllerlib::IController> m_controller;
    int32_t m_polling_thread_priority;
    int32_t m_polling_timeout_ms;

    std::unique_ptr<PageAligned<0x2000>> m_thread_stack = std::make_unique<PageAligned<0x2000>>();
    Thread m_Thread{};
    bool m_ThreadIsRunning = false;

    // Handed from the caller of QueueMapping to the input thread, the only one that reads the mapping.
    std::mutex m_mappingMutex;
    controllerlib::ControllerConfig m_pendingMapping;
    std::atomic<bool> m_mappingPending{false};
    void ApplyPendingMapping();

    // Describes the pad to hiddbg as whatever the input is about to be attached as. Both
    // handlers create their devices through it.
    void BuildHdlsDeviceInfo(HiddbgHdlsDeviceInfo *deviceInfo, uint16_t input_idx);
    bool IsAttachingAsJoyCon(uint16_t input_idx) const { return controllerlib::IsJoyCon(m_controllerData[input_idx].m_attach_type); }

    virtual bool IsControllerAttached(uint16_t input_idx) = 0;
    virtual Result UpdateControllerState(const SwitchPadState &state, uint16_t input_idx) = 0;
    virtual Result AttachController(uint16_t input_idx) = 0;
    virtual Result DetachController(uint16_t input_idx) = 0;

    void OnRun();

public:
    // thread_priority (0x00~0x3F); 0x2C is the usual priority of the main thread, 0x3B is a special priority on cores 0..2 that enables preemptive multithreading (0x3F on core 3).
    SwitchVirtualGamepadHandler(std::unique_ptr<controllerlib::IController> &&controller, int32_t polling_timeout_ms, int8_t thread_priority = 0x30);
    ~SwitchVirtualGamepadHandler() override;

    Result Initialize() override;
    virtual void Exit();

    Result InitThread();
    void ExitThread();

    // Called in a loop by the input thread.
    virtual controllerlib::Status UpdateInput(uint32_t timeout_us);
    virtual Result UpdateOutput();

    static void ConvertAxisToSwitchAxis(float x, float y, int32_t *x_out, int32_t *y_out);
    static void ConvertMotionToSwitchMotion(const controllerlib::NormalizedMotion &motion, HidVector *acceleration, HidVector *angular_velocity);
    static u8 ControllerTypeToDeviceType(controllerlib::ControllerType type);

    inline controllerlib::IController *GetController() { return m_controller.get(); }
    controllerlib::IUSBDevice *GetDevice() override { return m_controller->GetDevice(); }
    SwitchVirtualGamepadHandler *AsGamepad() override { return this; }

    // Takes effect before the next input read, on the input thread; safe from any thread.
    void QueueMapping(const controllerlib::ControllerConfig &config);
};