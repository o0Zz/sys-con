#pragma once

#include "controllerlib/drivers/BaseController.h"

namespace controllerlib
{
    constexpr size_t WiiInputBufferSize = 37;
    constexpr int WiiMaxInputs = 4;

    class WiiController : public BaseController
    {
    protected:
        uint8_t m_current_wii_controller_idx = 0;
        uint8_t m_buffer[WiiInputBufferSize];
        bool m_is_connected[WiiMaxInputs];
        bool m_rumble_supported[WiiMaxInputs];
        uint8_t rumbleData[5] = {0x11, 0, 0, 0, 0};

        Status ReadNextBuffer(uint8_t *buffer, size_t *size, uint16_t *input_idx, uint32_t timeout_us) override;

    public:
        WiiController(std::unique_ptr<IUSBDevice> &&device,
                      const ControllerConfig &config,
                      std::unique_ptr<ILogger> &&logger);

        virtual ~WiiController();

        Status Initialize() override;

        Status ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx) override;

        bool Support(ControllerFeature feature) const override { return feature == ControllerFeature::Rumble; }

        Status SetRumble(uint16_t input_idx, const RumbleValue &rumble) override;

        uint16_t GetInputCount() override;

        bool IsControllerConnected(uint16_t input_idx) override;
    };
} // namespace controllerlib
