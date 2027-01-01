#include "controllerlib/drivers/Xbox360Controller.h"

namespace controllerlib
{
    // https://www.partsnotincluded.com/understanding-the-xbox-360-wired-controllers-usb-data/

    Xbox360Controller::Xbox360Controller(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, std::unique_ptr<ILogger> &&logger)
        : BaseController(std::move(device), config, std::move(logger))
    {
    }

    Xbox360Controller::~Xbox360Controller()
    {
    }

    Status Xbox360Controller::Initialize()
    {
        Status result = BaseController::Initialize();
        if (result != Status::Success)
            return result;

        (void)SetLED(0, XBOX360LED_TOPLEFT);

        return Status::Success;
    }

    void Xbox360Controller::DecodeReport(const Xbox360ButtonData *buttonData, RawInputData *rawData)
    {
        rawData->buttons[1] = buttonData->button1;
        rawData->buttons[2] = buttonData->button2;
        rawData->buttons[3] = buttonData->button3;
        rawData->buttons[4] = buttonData->button4;
        rawData->buttons[5] = buttonData->button5;
        rawData->buttons[6] = buttonData->button6;
        rawData->buttons[7] = buttonData->button7;
        rawData->buttons[8] = buttonData->button8;
        rawData->buttons[9] = buttonData->button9;
        rawData->buttons[10] = buttonData->button10;
        rawData->buttons[11] = buttonData->button11;

        rawData->analog[AnalogAxis::Rx] = BaseController::Normalize(buttonData->Rx, 0, 255);
        rawData->analog[AnalogAxis::Ry] = BaseController::Normalize(buttonData->Ry, 0, 255);
        rawData->analog[AnalogAxis::X] = BaseController::Normalize(buttonData->X, -32768, 32767);
        rawData->analog[AnalogAxis::Y] = BaseController::Normalize(-buttonData->Y, -32768, 32767);
        rawData->analog[AnalogAxis::Z] = BaseController::Normalize(buttonData->Z, -32768, 32767);
        rawData->analog[AnalogAxis::Rz] = BaseController::Normalize(-buttonData->Rz, -32768, 32767);

        rawData->buttons[DPAD_UP_BUTTON_ID] = buttonData->dpad_up;
        rawData->buttons[DPAD_RIGHT_BUTTON_ID] = buttonData->dpad_right;
        rawData->buttons[DPAD_DOWN_BUTTON_ID] = buttonData->dpad_down;
        rawData->buttons[DPAD_LEFT_BUTTON_ID] = buttonData->dpad_left;
    }

    Status Xbox360Controller::ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx)
    {
        (void)input_idx;
        Xbox360ButtonData *buttonData = reinterpret_cast<Xbox360ButtonData *>(buffer);

        // The pad also sends 3-byte status packets (LED, rumble, headset): not input.
        if (size < sizeof(Xbox360ButtonData) || buttonData->type != XBOX360INPUT_BUTTON)
            return Status::NothingTodo;

        DecodeReport(buttonData, rawData);
        return Status::Success;
    }

    Status Xbox360Controller::SetRumble(uint16_t input_idx, const RumbleValue &rumble)
    {
        if (m_out_pipes.size() <= input_idx)
            return Status::InvalidIndex;

        const uint8_t rumbleData[]{0x00, 0x08, 0x00,
                                   (uint8_t)ScaleAmplitude(rumble.LowAmplitude(), 255),
                                   (uint8_t)ScaleAmplitude(rumble.HighAmplitude(), 255),
                                   0x00, 0x00, 0x00};

        return m_out_pipes[input_idx]->Write(rumbleData, sizeof(rumbleData));
    }

    Status Xbox360Controller::SetPlayerLed(uint16_t input_idx, uint8_t player_idx)
    {
        if (player_idx >= Xbox360LedPlayers)
            return Status::InvalidIndex;

        return SetLED(input_idx, static_cast<Xbox360LEDValue>(XBOX360LED_TOPLEFT + player_idx));
    }

    Status Xbox360Controller::SetLED(uint16_t input_idx, Xbox360LEDValue value)
    {
        uint8_t ledPacket[]{0x01, 0x03, (uint8_t)(value)};
        if (m_out_pipes.size() <= input_idx)
            return Status::Success;

        return m_out_pipes[input_idx]->Write(ledPacket, sizeof(ledPacket));
    }
} // namespace controllerlib
