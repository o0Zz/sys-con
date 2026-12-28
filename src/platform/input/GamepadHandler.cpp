#include "GamepadHandler.h"
#include "HorizonResult.h"
#include "Log.h"
#include <chrono>
#include <cstring>

using namespace controllerlib;

namespace syscon
{
    namespace
    {
        // Input is handled on CPU 3.
        constexpr int InputCore = 3;

        constexpr struct
        {
            GamepadButton button;
            u64 npad_mask;
        } NpadButtons[] = {
            {GamepadButton::X, HidNpadButton_X},
            {GamepadButton::A, HidNpadButton_A},
            {GamepadButton::B, HidNpadButton_B},
            {GamepadButton::Y, HidNpadButton_Y},
            {GamepadButton::LeftStickClick, HidNpadButton_StickL},
            {GamepadButton::RightStickClick, HidNpadButton_StickR},
            {GamepadButton::L, HidNpadButton_L},
            {GamepadButton::R, HidNpadButton_R},
            {GamepadButton::ZL, HidNpadButton_ZL},
            {GamepadButton::ZR, HidNpadButton_ZR},
            {GamepadButton::Minus, HidNpadButton_Minus},
            {GamepadButton::Plus, HidNpadButton_Plus},
            {GamepadButton::DpadUp, HidNpadButton_Up},
            {GamepadButton::DpadRight, HidNpadButton_Right},
            {GamepadButton::DpadDown, HidNpadButton_Down},
            {GamepadButton::DpadLeft, HidNpadButton_Left},
            {GamepadButton::Capture, HiddbgNpadButton_Capture},
            {GamepadButton::Home, HiddbgNpadButton_Home},
        };

        // Half the stick's travel, so a resting stick never turns L+R into a Joy-Con chord.
        constexpr s32 ChordStickThreshold = JOYSTICK_MAX / 2;

        // ZL+ZR counts too: pads that put their shoulder pair on ZL/ZR (fighting and NSO layouts) keep it.
        bool HoldsReattachChord(const PadState &state)
        {
            return ((state.buttons & HidNpadButton_L) && (state.buttons & HidNpadButton_R)) ||
                   ((state.buttons & HidNpadButton_ZL) && (state.buttons & HidNpadButton_ZR));
        }

        /*
            Holding Left or Right with the chord picks a sideways Joy-Con of that side instead of the
            configured type, for games that only take single Joy-Cons: a virtual Joy-Con can never
            send SL+SR (HDLS masks bits 20-27), so this is the only way to get one.
        */
        bool ChordJoyCon(const PadState &state, ControllerType *type_out)
        {
            if ((state.buttons & HidNpadButton_Left) || state.analog_stick_l.x < -ChordStickThreshold)
                *type_out = ControllerType::JoyLeft;
            else if ((state.buttons & HidNpadButton_Right) || state.analog_stick_l.x > ChordStickThreshold)
                *type_out = ControllerType::JoyRight;
            else
                return false;
            return true;
        }

        s32 DpadAxis(u64 buttons, u64 negative, u64 positive, s32 stick)
        {
            if (buttons & negative)
                return JOYSTICK_MIN;
            if (buttons & positive)
                return JOYSTICK_MAX;
            return stick;
        }

        /*
            Games read a sideways Joy-Con turned a quarter: measured in Virtua Racing, a left one's
            Right button is the top face button, Up the right one, and stick up steers left. The
            pad's face buttons are moved to the Joy-Con button in the same place once turned, and
            its stick and D-pad - a lone Joy-Con has one stick and no D-pad - turned back, so the
            pad plays as it is held. Left/Down for the left Joy-Con's bottom/left are inferred.
        */
        PadState ToSidewaysJoyCon(const PadState &pad, ControllerType side)
        {
            constexpr struct
            {
                u64 pad;
                u64 left;
                u64 right;
            } FaceButtons[] = {
                {HidNpadButton_X, HidNpadButton_Right, HidNpadButton_Y},
                {HidNpadButton_A, HidNpadButton_Up, HidNpadButton_X},
                {HidNpadButton_B, HidNpadButton_Left, HidNpadButton_A},
                {HidNpadButton_Y, HidNpadButton_Down, HidNpadButton_B},
            };

            const bool left = side == ControllerType::JoyLeft;

            PadState joycon = pad;
            joycon.buttons = pad.buttons & (HiddbgNpadButton_Home | HiddbgNpadButton_Capture);

            for (const auto &entry : FaceButtons)
            {
                if (pad.buttons & entry.pad)
                    joycon.buttons |= left ? entry.left : entry.right;
            }

            if (pad.buttons & (HidNpadButton_Plus | HidNpadButton_Minus))
                joycon.buttons |= left ? HidNpadButton_Minus : HidNpadButton_Plus;
            if (pad.buttons & (HidNpadButton_StickL | HidNpadButton_StickR))
                joycon.buttons |= left ? HidNpadButton_StickL : HidNpadButton_StickR;
            joycon.buttons |= pad.buttons & (left ? (HidNpadButton_L | HidNpadButton_ZL) : (HidNpadButton_R | HidNpadButton_ZR));

            const s32 x = DpadAxis(pad.buttons, HidNpadButton_Left, HidNpadButton_Right, pad.analog_stick_l.x);
            const s32 y = DpadAxis(pad.buttons, HidNpadButton_Down, HidNpadButton_Up, pad.analog_stick_l.y);

            joycon.analog_stick_l = {};
            joycon.analog_stick_r = {};
            if (left)
                joycon.analog_stick_l = {y, -x};
            else
                joycon.analog_stick_r = {-y, x};

            return joycon;
        }
    } // namespace



    /*
        Only a transfer that failed means the device may be gone. A report the driver could not use
        (a status packet, another report id, a short frame) is skipped: backing off for it would
        freeze the pad for 100 ms each time.
    */
    static bool IsDeviceFailure(Status status)
    {
        switch (status)
        {
            case Status::ReadFailed:
            case Status::WriteFailed:
            case Status::InvalidEndpoint:
            case Status::OpenFailed:
            case Status::UsbEndpointOpen:
            case Status::UsbInterfaceAcquire:
            case Status::NoInterfaces:
            case Status::UnknownError:
                return true;
            default:
                return false;
        }
    }

    GamepadHandler::GamepadHandler(std::unique_ptr<IController> &&controller, const PadStyle &style, int32_t polling_timeout_ms, int8_t thread_priority)
        : m_controller(std::move(controller)),
          m_style(style),
          m_polling_timeout_ms(polling_timeout_ms),
          m_thread(0x2000, thread_priority, InputCore)
    {
    }

    GamepadHandler::~GamepadHandler()
    {
        // Stop() calls virtuals, so the derived destructor must have run it already.
    }

    Result GamepadHandler::Start()
    {
        LogDebug("GamepadHandler[%04x-%04x] Starting ...", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct());

        Status status = m_controller->Initialize();
        if (Failed(status))
        {
            LogError("GamepadHandler[%04x-%04x] Controller initialization failed: %s", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), ToString(status));
            return ToHorizonResult(status);
        }

        return 0;
    }

    void GamepadHandler::Stop()
    {
        // Capture these before m_controller->Exit() tears down the underlying device - querying
        // them afterwards crashed (null deref) during power state (sleep/shutdown) transitions.
        uint16_t vendor = m_controller->GetDevice()->GetVendor();
        uint16_t product = m_controller->GetDevice()->GetProduct();

        LogDebug("GamepadHandler[%04x-%04x] Stopping ...", vendor, product);

        m_thread.Stop();

        m_controller->Exit();

        for (int i = 0; i < m_controller->GetInputCount(); i++)
            DetachController(i);

        LogInfo("GamepadHandler[%04x-%04x] Stopped !", vendor, product);
    }

    void GamepadHandler::OnRun()
    {
        Status rc = Status::Success;
        LogDebug("GamepadHandler InputThread running ...");

        /*
         Every endpoint keeps a transfer posted, so reports are captured on all interfaces at once, but an
         idle sweep waits on the event of a single endpoint: a report landing on another one is only seen
         when that wait ends. Splitting the timeout across the interfaces bounds that delay (Xbox 360
         wireless: 4). UpdateOutput only runs between reads, so on a pad at rest the timeout is also how
         late a rumble change is applied.
        */
        uint32_t polling_timeout_us = (m_polling_timeout_ms * 1000) / m_controller->GetDevice()->GetInterfaces().size();

        do
        {
            auto startTimer = std::chrono::steady_clock::now();

            ApplyPendingMapping();
            rc = UpdateInput(polling_timeout_us);
            (void)UpdateOutput();

            s64 execution_time_us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - startTimer).count();

            if ((rc != Status::Timeout) && (execution_time_us > 30000)) // 30ms
                LogWarning("GamepadHandler UpdateInputOutput took: %d ms !", static_cast<int>(execution_time_us / 1000));

            if (IsDeviceFailure(rc))
            {
                /*
                This case is a "normal case" and happen when the controller is disconnected
                Sleep for 100ms second before retrying, provide time to other threads to detect the controller disconnection
                Otherwise, the thread will be too busy and will not let the other threads to run and the nintendo switch will freeze
                */
                svcSleepThread(100000000);
            }

        } while (!m_thread.IsStopRequested());

        LogDebug("GamepadHandler InputThread stopped !");
    }

    void GamepadHandler::QueueMapping(const ControllerConfig &config)
    {
        std::lock_guard<std::mutex> lock(m_mapping_mutex);
        m_pending_mapping = config;
        m_mapping_pending = true;
    }

    void GamepadHandler::ApplyPendingMapping()
    {
        if (!m_mapping_pending.exchange(false))
            return;

        {
            std::lock_guard<std::mutex> lock(m_mapping_mutex);
            m_controller->SetMapping(m_pending_mapping);
        }
        LogInfo("Controller[%04x-%04x] mapping reloaded", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct());
    }

    Result GamepadHandler::StartThread()
    {
        return m_thread.Start([this] { OnRun(); });
    }

    Status GamepadHandler::UpdateInput(uint32_t timeout_us)
    {
        uint16_t input_idx = 0;
        NormalizedButtonData buttonData{};
        PadState state{};

        Status read_rc = m_controller->ReadInput(&buttonData, &input_idx, timeout_us);

        if (input_idx >= MaxControllerInputs)
        {
            /*
                Input_idx can be bigger than MaxControllerInputs if the controller has more usb endpoint than MaxControllerInputs.
                This case happen with Steam Controller and puck that report 5 usb Endpoint
            */
            LogDebug("GamepadHandler[%04x-%04x] Invalid input index: %d !", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx);
            return Status::InvalidIndex;
        }

        /*
            Note: We must not return here if readInput fail, because it might have change the ControllerConnected state.
            So, we must check if the controller is connected and detach it if it's not.
            This case happen with wireless Xbox 360 controllers
        */

        if (m_inputs[input_idx].connected != m_controller->IsControllerConnected(input_idx)) // State changed ?
        {
            LogDebug("GamepadHandler[%04x-%04x] Controller connection state changed on idx: %d !", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx);

            m_inputs[input_idx].connected = m_controller->IsControllerConnected(input_idx);
            if (m_inputs[input_idx].connected)
            {
                // If state change to connected, we need to re-attach the controller ASAP
                m_inputs[input_idx].reattach = true;
                m_inputs[input_idx].attach_type = m_style.type;
            }
            else
            {
                LogDebug("GamepadHandler[%04x-%04x] Detaching controller on idx: %d !", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx);
                DetachController(input_idx);
            }
        }

        if (m_inputs[input_idx].connected == false)
            return read_rc; // No need to update the controller state if it's not connected

        /*
            A pad at rest sends nothing, and the console can take it away in that silence - the
            grip/order screen does. Asking on the idle path too is what lets the MITM give the slot
            back at once rather than on the next button press; both handlers answer from memory.
        */
        if (read_rc == Status::Timeout)
            IsControllerAttached(input_idx);

        if (read_rc != Status::Success)
            return read_rc;

        auto startTimer = std::chrono::steady_clock::now();

        for (const auto &entry : NpadButtons)
        {
            if (buttonData.buttons[entry.button])
                state.buttons |= entry.npad_mask;
        }

        ConvertAxisToSwitchAxis(buttonData.sticks[0].axis_x, buttonData.sticks[0].axis_y, &state.analog_stick_l.x, &state.analog_stick_l.y);
        ConvertAxisToSwitchAxis(buttonData.sticks[1].axis_x, buttonData.sticks[1].axis_y, &state.analog_stick_r.x, &state.analog_stick_r.y);

        state.has_motion = m_controller->Support(ControllerFeature::Motion);
        if (state.has_motion)
            ConvertMotionToSwitchMotion(buttonData.motion, &state.acceleration, &state.angular_velocity);

        state.trigger_zl = static_cast<u32>(buttonData.trigger_zl * JOYSTICK_MAX);
        state.trigger_zr = static_cast<u32>(buttonData.trigger_zr * JOYSTICK_MAX);

        /*
            The type is settled on the first report with the chord held, so the direction has to be
            held before L+R or ZL+ZR is pressed.
        */
        GamepadInput &data = m_inputs[input_idx];
        if (!IsControllerAttached(input_idx) && !data.reattach && HoldsReattachChord(state))
        {
            data.attach_type = m_style.type;
            ChordJoyCon(state, &data.attach_type);
            data.reattach = true;
        }

        if (m_inputs[input_idx].reattach)
        {
            LogInfo("GamepadHandler[%04x-%04x] Re-attaching controller on idx: %d as type %d !", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx, static_cast<int>(m_inputs[input_idx].attach_type));
            AttachController(input_idx);
            m_inputs[input_idx].reattach = false;
        }

        // We get the button inputs from the input packet and update the state of our controller
        LogDebug("GamepadHandler[%04x-%04x] Updating controller state on idx: %d !", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx);
        if (IsJoyCon(m_inputs[input_idx].attach_type))
            state = ToSidewaysJoyCon(state, m_inputs[input_idx].attach_type);

        Result res = UpdateControllerState(state, input_idx);

        s64 execution_time_us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - startTimer).count();
        LogPerf("GamepadHandler[%04x-%04x] UpdateInput took: %d us for idx: %d !", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), static_cast<int>(execution_time_us), input_idx);

        /*
            UpdateControllerState talks to hiddbg/HID and so returns a Horizon Result, but this
            function's caller works in Status. Log the Horizon code here, where it still carries
            its module/description, and hand back a Status rather than reinterpreting the bits.
        */
        if (R_FAILED(res))
        {
            LogError("GamepadHandler[%04x-%04x] Failed to update controller state on idx: %d - Error: 0x%08X (Module: 0x%X, Desc: 0x%X)", m_controller->GetDevice()->GetVendor(), m_controller->GetDevice()->GetProduct(), input_idx, res, R_MODULE(res), R_DESCRIPTION(res));
            return Status::WriteFailed;
        }

        return Status::Success;
    }

    Result GamepadHandler::UpdateOutput()
    {
        // hiddbg never reports vibration back, so only MitmGamepadHandler overrides this.
        return 0;
    }

    void GamepadHandler::BuildHdlsDeviceInfo(HiddbgHdlsDeviceInfo *deviceInfo, uint16_t input_idx)
    {
        memset(deviceInfo, 0, sizeof(*deviceInfo));

        const ControllerType type = m_inputs[input_idx].attach_type;
        deviceInfo->deviceType = ControllerTypeToDeviceType(type);
        // Rail would merge the Joy-Con into an existing controller, and Joy-Cons have no USB mode.
        deviceInfo->npadInterfaceType = IsJoyCon(type) ? HidNpadInterfaceType_Bluetooth : HidNpadInterfaceType_USB;

        // The grip colors are for Pro-Controller on [9.0.0+].
        deviceInfo->singleColorBody = __builtin_bswap32(m_style.body_color);
        deviceInfo->singleColorButtons = __builtin_bswap32(m_style.buttons_color);
        deviceInfo->colorLeftGrip = __builtin_bswap32(m_style.left_grip_color);
        deviceInfo->colorRightGrip = __builtin_bswap32(m_style.right_grip_color);
    }

    void GamepadHandler::ConvertAxisToSwitchAxis(float x, float y, int32_t *x_out, int32_t *y_out)
    {
        float floatRange = 2.0f;
        float newRange = (JOYSTICK_MAX - JOYSTICK_MIN);

        *x_out = (((x + 1.0f) * newRange) / floatRange) + JOYSTICK_MIN;
        *y_out = -((((y + 1.0f) * newRange) / floatRange) + JOYSTICK_MIN);
    }

    // SDL's frame (+Y up, +Z toward the player, accel as the reaction to gravity) to Horizon's.
    void GamepadHandler::ConvertMotionToSwitchMotion(const NormalizedMotion &motion, HidVector *acceleration, HidVector *angular_velocity)
    {
        constexpr float RadiansPerRevolution = 2.0f * 3.14159265358979f;

        *acceleration = {-motion.accel[0] / StandardGravity, motion.accel[2] / StandardGravity, -motion.accel[1] / StandardGravity};
        *angular_velocity = {motion.gyro[0] / RadiansPerRevolution, -motion.gyro[2] / RadiansPerRevolution, motion.gyro[1] / RadiansPerRevolution};
    }

    u8 GamepadHandler::ControllerTypeToDeviceType(ControllerType type)
    {
        constexpr struct
        {
            ControllerType type;
            u8 device_type;
        } DeviceTypes[] = {
            {ControllerType::ProWithBattery, HidDeviceType_FullKey3},
            {ControllerType::Tarragon, HidDeviceType_FullKey6},
            {ControllerType::Snes, HidDeviceType_Lucia},
            {ControllerType::PokeballPlus, HidDeviceType_Palma},
            {ControllerType::Gamecube, HidDeviceType_FullKey13},
            {ControllerType::Pro, HidDeviceType_FullKey15},
            {ControllerType::ThirdPartyPro, HidDeviceType_System19},
            {ControllerType::N64, HidDeviceType_Lagon},
            {ControllerType::Sega, HidDeviceType_Lager},
            {ControllerType::Nes, HidDeviceType_LarkNesLeft},
            {ControllerType::Famicom, HidDeviceType_LarkHvcLeft},
            {ControllerType::JoyLeft, HidDeviceType_JoyLeft2},
            {ControllerType::JoyRight, HidDeviceType_JoyRight1},
        };

        for (const auto &entry : DeviceTypes)
        {
            if (type == entry.type)
                return entry.device_type;
        }

        return HidDeviceType_FullKey15;
    }
} // namespace syscon
