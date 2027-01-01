#include "controllerlib/drivers/Xbox360WirelessController.h"

namespace controllerlib
{
    // https://www.partsnotincluded.com/understanding-the-xbox-360-wired-controllers-usb-data/

    static constexpr uint8_t reconnectPacket[]{0x08, 0x00, 0x0F, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    static constexpr uint8_t poweroffPacket[]{0x00, 0x00, 0x08, 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    static constexpr uint8_t initDriverPacket[]{0x00, 0x00, 0x02, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    Xbox360WirelessController::Xbox360WirelessController(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, std::unique_ptr<ILogger> &&logger)
        : BaseController(std::move(device), config, std::move(logger))
    {
        for (int i = 0; i < Xbox360MaxInputs; i++)
            m_is_connected[i] = false;
    }

    Xbox360WirelessController::~Xbox360WirelessController()
    {
    }

    Status Xbox360WirelessController::OpenInterfaces()
    {
        Status result = BaseController::OpenInterfaces();
        if (result != Status::Success)
            return result;

        // The receiver only announces a pad when it links, so pads linked before the host opened
        // it (a restart, a replugged receiver) are asked for, as xpad does.
        for (IUSBEndpoint *out : m_out_pipes)
            (void)out->Write(reconnectPacket, sizeof(reconnectPacket));

        return Status::Success;
    }

    void Xbox360WirelessController::CloseInterfaces()
    {
        for (uint16_t i = 0; i < Xbox360MaxInputs; i++)
        {
            if (m_is_connected[i])
                OnControllerDisconnect(i);
        }

        BaseController::CloseInterfaces();
    }

    Status Xbox360WirelessController::ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx)
    {
        // https://github.com/xboxdrv/xboxdrv/blob/stable/src/xbox360_controller.cpp
        // https://github.com/felis/USB_Host_Shield_2.0/blob/master/XBOXRECV.cpp

        // A link status report is only 2 bytes (08 80 / 08 00); everything else carries the 4-byte header.
        if (size < Xbox360WirelessStatusSize)
            return Status::UnexpectedData;

        /*
            input_idx selects the receiver slot this report came from. The receiver can expose
            more endpoints than we track slots for, so it must be range-checked before it is used
            to index m_is_connected. (Same guard as SteamController2026, see #107.)
        */
        if (*input_idx >= Xbox360MaxInputs)
            return Status::InvalidIndex;

        if (buffer[0] & 0x08) // Connect/Disconnect
        {
            bool is_connected = (buffer[1] & 0x80) != 0;

            if (m_is_connected[*input_idx] != is_connected)
            {
                if (is_connected)
                    OnControllerConnect(*input_idx);
                else
                    OnControllerDisconnect(*input_idx);
            }

            return Status::NothingTodo;
        }

        if (size < Xbox360WirelessHeaderSize)
            return Status::UnexpectedData;

        // Only byte 1 marks pad data, as in xpad: generic receivers vary bytes 2-3 (00 01 03 F0, 00 01 00 60, #139).
        if (buffer[0] == 0x00 && buffer[1] == 0x01)
        {
            // The payload starts after the 4-byte header, so that offset counts towards the size.
            if (size < Xbox360WirelessHeaderSize + sizeof(Xbox360ButtonData))
                return Status::UnexpectedData;

            Xbox360ButtonData *buttonData = reinterpret_cast<Xbox360ButtonData *>(buffer + Xbox360WirelessHeaderSize);

            if (buttonData->type == XBOX360INPUT_BUTTON)
            {
                // Generic receivers never send the 08 80 link report: pad data is their only sign of a pad (#139).
                if (!m_is_connected[*input_idx])
                    OnControllerConnect(*input_idx);

                Xbox360Controller::DecodeReport(buttonData, rawData);

                return Status::Success;
            }
        }

        return Status::NothingTodo;
    }

    uint16_t Xbox360WirelessController::GetInputCount()
    {
        return Xbox360MaxInputs;
    }

    Status Xbox360WirelessController::SetRumble(uint16_t input_idx, const RumbleValue &rumble)
    {
        if (m_out_pipes.size() <= input_idx)
            return Status::InvalidIndex;

        // The endpoint already selects the receiver slot, so byte 1 is the constant 0x01.
        const uint8_t rumbleData[]{0x00, 0x01, 0x0F, 0xC0, 0x00,
                                   (uint8_t)ScaleAmplitude(rumble.LowAmplitude(), 255),
                                   (uint8_t)ScaleAmplitude(rumble.HighAmplitude(), 255),
                                   0x00, 0x00, 0x00, 0x00, 0x00};

        return m_out_pipes[input_idx]->Write(rumbleData, sizeof(rumbleData));
    }

    bool Xbox360WirelessController::IsControllerConnected(uint16_t input_idx)
    {
        if (input_idx >= Xbox360MaxInputs)
            return false;

        return m_is_connected[input_idx];
    }

    Status Xbox360WirelessController::SetPlayerLed(uint16_t input_idx, uint8_t player_idx)
    {
        if (player_idx >= Xbox360LedPlayers)
            return Status::InvalidIndex;

        return SetLED(input_idx, static_cast<Xbox360LEDValue>(XBOX360LED_TOPLEFT + player_idx));
    }

    Status Xbox360WirelessController::SetLED(uint16_t input_idx, Xbox360LEDValue value)
    {
        uint8_t ledPacket[]{0x00, (uint8_t)(input_idx + 1), 0x08, (uint8_t)(value | 0x40), 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        if (m_out_pipes.size() <= input_idx)
            return Status::Success;

        return m_out_pipes[input_idx]->Write(ledPacket, sizeof(ledPacket));
    }

    void Xbox360WirelessController::OnControllerConnect(uint16_t input_idx)
    {
        m_logger->Log(LogLevel::Info, "Xbox360WirelessController Wireless controller connected (Idx: %d) ...", input_idx);

        if (m_out_pipes.size() > input_idx)
        {
            (void)m_out_pipes[input_idx]->Write(reconnectPacket, sizeof(reconnectPacket));
            (void)m_out_pipes[input_idx]->Write(initDriverPacket, sizeof(initDriverPacket));
        }

        (void)SetLED(input_idx, (Xbox360LEDValue)((int)XBOX360LED_TOPLEFT + input_idx));

        m_is_connected[input_idx] = true;
    }

    void Xbox360WirelessController::OnControllerDisconnect(uint16_t input_idx)
    {
        m_logger->Log(LogLevel::Info, "Xbox360WirelessController Wireless controller disconnected (Idx: %d) ...", input_idx);

        if (m_out_pipes.size() > input_idx)
            (void)m_out_pipes[input_idx]->Write(poweroffPacket, sizeof(poweroffPacket));

        m_is_connected[input_idx] = false;
    }
} // namespace controllerlib
