#pragma once

#include "controllerlib/drivers/BaseController.h"
#include <chrono>

namespace controllerlib
{
    /*
        Switch 2 Pro Controller (057e:2069) over USB.

        Interface 0 is HID and carries the reports, interface 1 is vendor specific and takes the
        commands; the audio interfaces are left to the console. Until it has been told to, the
        controller sends nothing.

        References: https://github.com/ndeadly/switch2_controller_research and SDL's
        SDL_hidapi_switch2.c.
    */
    class Switch2ProController : public BaseController
    {
    public:
        static constexpr uint16_t VendorId = 0x057e;
        static constexpr uint16_t ProductId = 0x2069;

        struct AxisCalibration
        {
            uint16_t neutral;
            uint16_t max; // Travel above neutral
            uint16_t min; // Travel below neutral
        };

        struct StickCalibration
        {
            AxisCalibration x{2048, 1600, 1600};
            AxisCalibration y{2048, 1600, 1600};
        };

        Switch2ProController(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, std::unique_ptr<ILogger> &&logger);

        Status Initialize() override;
        Status OpenInterfaces() override;

        Status ReadInput(NormalizedButtonData *normalData, uint16_t *input_idx, uint32_t timeout_us) override;
        Status ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx) override;

        size_t GetMaxInputBufferSize() override { return 64; }

        bool Support(ControllerFeature feature) const override { return feature == ControllerFeature::PlayerLed || feature == ControllerFeature::Rumble || feature == ControllerFeature::Motion; }
        Status SetRumble(uint16_t input_idx, const RumbleValue &rumble) override;
        Status SetPlayerLed(uint16_t input_idx, uint8_t player_idx) override;

        const StickCalibration &GetLeftCalibration() const { return m_left_calibration; }

    private:
        // Sends a command and waits for its own reply; the reply's size, 0 when none came.
        size_t Command(const uint8_t *command, size_t size, uint8_t *reply, size_t reply_size);
        size_t ReadReply(uint8_t *reply, size_t reply_size, uint32_t timeout_us);
        void DiscardReplies(uint32_t timeout_us);

        bool ReadFlashBlock(uint32_t address, uint8_t *block);
        // The user's calibration when there is one, else the factory's.
        void ReadCalibration(const char *name, uint32_t factory_address, uint32_t user_address, StickCalibration *calibration);
        int StartReports();

        void ParseMotion(const uint8_t *data);
        void SendRumble();

        IUSBEndpoint *m_command_in = nullptr;
        IUSBEndpoint *m_command_out = nullptr;

        StickCalibration m_left_calibration;
        StickCalibration m_right_calibration;

        // The orientation comes as a unit quaternion; the rotation rate is what changed since the last one.
        NormalizedMotion m_motion;
        float m_orientation[4]{};
        uint16_t m_motion_sample = 0;
        bool m_motion_started = false;

        uint8_t m_player_idx = 0;

        RumbleValue m_rumble;
        bool m_rumble_changed = false;
        uint8_t m_rumble_counter = 0;
        std::chrono::steady_clock::time_point m_last_rumble;

        std::chrono::steady_clock::time_point m_last_report;
        std::chrono::seconds m_restart_delay{0};
    };
} // namespace controllerlib
