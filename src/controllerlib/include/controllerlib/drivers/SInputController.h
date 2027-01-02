#pragma once

#include "controllerlib/drivers/BaseController.h"

namespace controllerlib
{
    constexpr size_t SInputInputBufferSize = 64;
    constexpr size_t SInputCommandBufferSize = 48;

    constexpr uint8_t SInputReportIdInput = 0x01;
    constexpr uint8_t SInputReportIdReply = 0x02;
    constexpr uint8_t SInputReportIdCommand = 0x03;

    constexpr uint8_t SInputCommandHaptic = 0x01;
    constexpr uint8_t SInputCommandFeatures = 0x02;
    constexpr uint8_t SInputCommandPlayerLed = 0x03;
    constexpr uint8_t SInputHapticTypeRumble = 0x02;

    constexpr uint8_t SInputFeaturePlayerLed = 0x02;
    constexpr uint8_t SInputFeatureAccelerometer = 0x04;
    constexpr uint8_t SInputFeatureGyroscope = 0x08;

    // References used:
    // https://github.com/HandHeldLegend/SINPUT-LIB-HID
    // https://github.com/libsdl-org/SDL/blob/main/src/joystick/hidapi/SDL_hidapi_sinput.c

    _PACKED(struct SInputButtonData {
        uint8_t report_id;
        uint8_t plug_status;
        uint8_t charge_percent;

        uint8_t south : 1;
        uint8_t east : 1;
        uint8_t west : 1;
        uint8_t north : 1;
        uint8_t dpad_up : 1;
        uint8_t dpad_down : 1;
        uint8_t dpad_left : 1;
        uint8_t dpad_right : 1;

        uint8_t stick_left : 1;
        uint8_t stick_right : 1;
        uint8_t l_bumper : 1;
        uint8_t r_bumper : 1;
        uint8_t l_trigger : 1;
        uint8_t r_trigger : 1;
        uint8_t l_paddle_1 : 1;
        uint8_t r_paddle_1 : 1;

        uint8_t start : 1;
        uint8_t select : 1;
        uint8_t guide : 1;
        uint8_t share : 1;
        uint8_t l_paddle_2 : 1;
        uint8_t r_paddle_2 : 1;
        uint8_t l_touchpad : 1;
        uint8_t r_touchpad : 1;

        uint8_t power : 1;
        uint8_t misc_4 : 1;
        uint8_t misc_5 : 1;
        uint8_t misc_6 : 1;
        uint8_t misc_7 : 1;
        uint8_t misc_8 : 1;
        uint8_t misc_9 : 1;
        uint8_t misc_10 : 1;

        int16_t left_x;
        int16_t left_y;
        int16_t right_x;
        int16_t right_y;
        int16_t trigger_l;
        int16_t trigger_r;

        uint32_t imu_timestamp_us;
        int16_t accel_x;
        int16_t accel_y;
        int16_t accel_z;
        int16_t gyro_x;
        int16_t gyro_y;
        int16_t gyro_z;

        int16_t touchpad_1_x;
        int16_t touchpad_1_y;
        int16_t touchpad_1_pressure;
        int16_t touchpad_2_x;
        int16_t touchpad_2_y;
        int16_t touchpad_2_pressure;

        // 17 further reserved bytes follow, up to the 64 byte report.
    });

    static_assert(sizeof(SInputButtonData) == 47, "SInput input report layout must stay on the wire offsets SDL uses");

    // Reply to SInputCommandFeatures, as it follows the report id and command id bytes.
    _PACKED(struct SInputFeatures {
        uint16_t protocol_version;
        uint8_t feature_flags_0;
        uint8_t feature_flags_1;
        uint8_t gamepad_type;
        uint8_t face_style;
        uint16_t polling_rate_us;
        uint16_t accel_range_g;
        uint16_t gyro_range_dps;
    });

    class SInputController : public BaseController
    {
    public:
        SInputController(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, std::unique_ptr<ILogger> &&logger);
        virtual ~SInputController() override;

        Status Initialize() override;

        virtual Status ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx) override;

        bool Support(ControllerFeature feature) const override
        {
            return feature == ControllerFeature::Rumble || (feature == ControllerFeature::Motion && m_motion_supported) ||
                   (feature == ControllerFeature::PlayerLed && m_player_led_supported);
        }

        virtual Status SetRumble(uint16_t input_idx, const RumbleValue &rumble) override;
        Status SetPlayerLed(uint16_t input_idx, uint8_t player_idx) override;

        virtual size_t GetMaxInputBufferSize() override;

    private:
        Status ParseFeatures(const uint8_t *buffer, size_t size);

        bool m_features_received = false;
        bool m_motion_supported = false;
        bool m_player_led_supported = false;
        float m_accel_scale = 0.0f;
        float m_gyro_scale = 0.0f;
    };
} // namespace controllerlib
