#pragma once

#include "controllerlib/drivers/BaseController.h"
#include "controllerlib/drivers/Xbox360Controller.h"

namespace controllerlib
{
    constexpr int Xbox360MaxInputs = 4;

    // Every report from the wireless receiver is prefixed with a 4-byte receiver header;
    // the controller payload starts after it.
    constexpr size_t Xbox360WirelessHeaderSize = 4;
    constexpr size_t Xbox360WirelessStatusSize = 2;

    class Xbox360WirelessController : public BaseController
    {
    private:
        bool m_is_connected[Xbox360MaxInputs];

        Status SetLED(uint16_t input_idx, Xbox360LEDValue value);

        void OnControllerConnect(uint16_t input_idx);
        void OnControllerDisconnect(uint16_t input_idx);

    public:
        Xbox360WirelessController(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, std::unique_ptr<ILogger> &&logger);
        virtual ~Xbox360WirelessController() override;

        Status OpenInterfaces() override;
        void CloseInterfaces() override;

        virtual Status ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx) override;

        bool Support(ControllerFeature feature) const override { return feature == ControllerFeature::Rumble || feature == ControllerFeature::PlayerLed; }

        uint16_t GetInputCount() override;

        Status SetRumble(uint16_t input_idx, const RumbleValue &rumble) override;
        Status SetPlayerLed(uint16_t input_idx, uint8_t player_idx) override;

        bool IsControllerConnected(uint16_t input_idx) override;
    };
} // namespace controllerlib
