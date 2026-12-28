#include "HdlsGamepadHandler.h"
#include "Log.h"
#include <algorithm>

using namespace controllerlib;

namespace syscon
{
    HdlsGamepadHandler::HdlsGamepadHandler(std::unique_ptr<IController> &&controller, const PadStyle &style, int32_t polling_timeout_ms, int8_t thread_priority)
        : GamepadHandler(std::move(controller), style, polling_timeout_ms, thread_priority)
    {
    }

    HdlsGamepadHandler::~HdlsGamepadHandler()
    {
        Stop();
    }

    Result HdlsGamepadHandler::Start()
    {
        Result rc = GamepadHandler::Start();
        if (R_FAILED(rc))
            return rc;

        LogDebug("HdlsGamepadHandler[%04x-%04x] Initializing HDL state ...", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct());

        for (int i = 0; i < m_controller->GetInputCount(); i++)
        {
            m_devices[i] = {};

            LogDebug("HdlsGamepadHandler[%04x-%04x] Initializing HDL device idx: %d (Controller type: %d) ...", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), i, static_cast<int>(m_style.type));

            m_devices[i].state.battery_level = 4; // Set battery charge to full.
            m_devices[i].state.analog_stick_l.x = 0;
            m_devices[i].state.analog_stick_l.y = 0;
            m_devices[i].state.analog_stick_r.x = 0;
            m_devices[i].state.analog_stick_r.y = 0;
        }

        LogDebug("HdlsGamepadHandler[%04x-%04x] HDL state successfully initialized !", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct());

        rc = StartThread();
        if (R_FAILED(rc))
            return rc;

        LogInfo("HdlsGamepadHandler[%04x-%04x] Initialized !", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct());

        return 0;
    }

    bool HdlsGamepadHandler::IsControllerAttached(uint16_t input_idx)
    {
        return m_devices[input_idx].handle.handle != 0;
    }

    Result HdlsGamepadHandler::AttachController(uint16_t input_idx)
    {
        if (IsControllerAttached(input_idx))
            return 0;

        LogDebug("HdlsGamepadHandler[%04x-%04x] Attaching device for input: %d ...", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx);

        BuildHdlsDeviceInfo(&m_devices[input_idx].info, input_idx);

        Result rc = hiddbgAttachHdlsVirtualDevice(&m_devices[input_idx].handle, &m_devices[input_idx].info);
        if (R_FAILED(rc))
        {
            LogError("HdlsGamepadHandler[%04x-%04x] Failed to attach device for input: %d (Error: 0x%08X)!", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx, rc);
            return rc;
        }

        LogDebug("HdlsGamepadHandler[%04x-%04x] Attach - Idx: %d", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx);

        return 0;
    }

    Result HdlsGamepadHandler::DetachController(uint16_t input_idx)
    {
        if (!IsControllerAttached(input_idx))
            return 0;

        LogDebug("HdlsGamepadHandler[%04x-%04x] Detaching device for input: %d ...", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx);

        hiddbgDetachHdlsVirtualDevice(m_devices[input_idx].handle);
        m_devices[input_idx].handle.handle = 0;

        return 0;
    }

    /*
        hiddbg takes acceleration and an angle, not angular velocity, so the angle is integrated
        here. The step is capped so a report gap does not integrate the new rate over the whole gap.
    */
    static constexpr float MaxMotionStepS = 0.05f;

    static void UpdateHdlsMotion(HdlsDevice *data, const PadState &state)
    {
        HiddbgHdlsState *hdlState = &data->state;

        if (!state.has_motion)
        {
            hdlState->attribute = 0;
            return;
        }

        const u64 now = armGetSystemTick();
        const float dt_s = data->last_motion_tick == 0 ? 0.0f : std::min(armTicksToNs(now - data->last_motion_tick) / 1e9f, MaxMotionStepS);
        data->last_motion_tick = now;

        data->motion.Step(state.angular_velocity, dt_s);

        hdlState->six_axis_sensor_acceleration = state.acceleration;
        hdlState->six_axis_sensor_angle = data->motion.GetAngle();
        hdlState->attribute = HiddbgHdlsAttribute_HasVirtualSixAxisSensorAcceleration | HiddbgHdlsAttribute_HasVirtualSixAxisSensorAngle;
    }

    Result HdlsGamepadHandler::UpdateControllerState(const PadState &state, uint16_t input_idx)
    {
        HiddbgHdlsState *hdlState = &m_devices[input_idx].state;

        hdlState->buttons = state.buttons;
        hdlState->analog_stick_l = state.analog_stick_l;
        hdlState->analog_stick_r = state.analog_stick_r;
        UpdateHdlsMotion(&m_devices[input_idx], state);

        if (IsControllerAttached(input_idx))
        {
            LogDebug("HdlsGamepadHandler[%04x-%04x] UpdateHdlState - Idx: %d [Button: 0x%016llX LeftX: %d LeftY: %d RightX: %d RightY: %d]", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx, (unsigned long long)hdlState->buttons, hdlState->analog_stick_l.x, hdlState->analog_stick_l.y, hdlState->analog_stick_r.x, hdlState->analog_stick_r.y);
            Result rc = hiddbgSetHdlsState(m_devices[input_idx].handle, hdlState);
            if (R_FAILED(rc))
            {
                /*
                    The switch will automatically detach the controller if user goes to SYNC menu or if user enter in a game with only 1 controller (i.e: tftpd)
                    So, we must detach the controller if we failed to set the HDL state (In order to avoid a desync between the controller and the switch)
                    This case might also happen if user plugged a controller and we were not able to attach it (i.e: if the game do no accept more controller)
                */

                LogError("HdlsGamepadHandler[%04x-%04x] UpdateHdlState failed on idx: %d - Error: 0x%08X (Module: 0x%X, Desc: 0x%X) - Detaching controller ...", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx, rc, R_MODULE(rc), R_DESCRIPTION(rc));
                DetachController(input_idx);

                return rc;
            }
        }

        return 0;
    }
} // namespace syscon
