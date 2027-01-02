#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include "controllerlib/drivers/SwitchController.h"
#include "mocks/Device.h"
#include "mocks/Logger.h"
#include "mocks/USBEndpoint.h"
#include "mocks/USBInterface.h"
#include <cstring>

using namespace controllerlib;

MATCHER_P2(BufferMatches, expected, size, "Matches buffer content")
{
    return std::memcmp(arg, expected, size) == 0;
}

namespace
{
    std::unique_ptr<SwitchController> MakeInitializedController(const ControllerConfig &config, MockUSBEndpoint **outEndpoint)
    {
        auto mockUSBEndpointIn = std::make_unique<MockUSBEndpoint>(IUSBEndpoint::Direction::In);
        auto mockUSBEndpointOut = std::make_unique<MockUSBEndpoint>(IUSBEndpoint::Direction::Out);
        *outEndpoint = mockUSBEndpointOut.get();

        EXPECT_CALL(*mockUSBEndpointIn, Open).WillOnce(testing::Return(Status::Success));
        EXPECT_CALL(*mockUSBEndpointOut, Open).WillOnce(testing::Return(Status::Success));
        EXPECT_CALL(*mockUSBEndpointIn, Read(testing::_, testing::_, testing::_)).WillRepeatedly(testing::Return(Status::Timeout));
        EXPECT_CALL(*mockUSBEndpointOut, Write(testing::_, testing::_)).Times(4).WillRepeatedly(testing::Return(Status::Success));

        auto controller = std::make_unique<SwitchController>(std::make_unique<MockDevice>(0x057e, 0x2009, std::make_unique<MockUSBInterface>(std::move(mockUSBEndpointIn), std::move(mockUSBEndpointOut))), config, std::make_unique<MockLogger>());
        EXPECT_EQ(controller->Initialize(), Status::Success);
        return controller;
    }
} // namespace

TEST(Controller, test_switch_button1)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    SwitchController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    uint8_t buffer[64] = {0x30, 0x0D, 0x91, 0x01, 0x80, 0x00, 0xB9, 0x77, 0x7D, 0xDB, 0xF7, 0x7B, 0x09, 0x00, 0x00, 0x00};
    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);

    EXPECT_TRUE(rawData.buttons[1]);
}

TEST(Controller, test_switch_lstick_left)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;

    SwitchController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    uint8_t buffer[64] = {0x30, 0xFC, 0x91, 0x00, 0x80, 0x00, 0xC6, 0xB1, 0x72, 0xE5, 0xE7, 0x79, 0x03, 0x00, 0x00, 0x00};
    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);

    EXPECT_FLOAT_EQ(rawData.analog[AnalogAxis::X], -1.0f);
}

TEST(Controller, test_switch_imu_newest_sample_in_sdl_frame)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    SwitchController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    uint8_t buffer[64] = {0x30};
    // Newest sample: flat on the table (+1 g on the sensor Z) and yawing at 1000 LSB.
    SwitchIMUSample newest{0, 0, 4096, 0, 0, 1000};
    SwitchIMUSample older{100, 100, 100, 100, 100, 100};
    memcpy(buffer + SWITCH_IMU_OFFSET, &newest, sizeof(newest));
    memcpy(buffer + SWITCH_IMU_OFFSET + sizeof(newest), &older, sizeof(older));

    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);

    EXPECT_TRUE(controller.Support(ControllerFeature::Motion));
    EXPECT_FLOAT_EQ(rawData.motion.accel[0], 0.0f);
    EXPECT_FLOAT_EQ(rawData.motion.accel[1], StandardGravity);
    EXPECT_FLOAT_EQ(rawData.motion.accel[2], 0.0f);
    EXPECT_FLOAT_EQ(rawData.motion.gyro[1], 1000.0f * RadiansPerDegree / 14.2842f);
    EXPECT_FLOAT_EQ(rawData.motion.gyro[0], 0.0f);
}

TEST(Controller, test_switch_rejects_report_without_imu)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    SwitchController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    uint8_t buffer[48] = {0x30};
    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::UnexpectedData);
}

TEST(Controller, test_switch_init_handshake_writes_before_reading)
{
    ControllerConfig config;

    auto mockUSBEndpointIn = std::make_unique<MockUSBEndpoint>(IUSBEndpoint::Direction::In);
    auto mockUSBEndpointOut = std::make_unique<MockUSBEndpoint>(IUSBEndpoint::Direction::Out);
    EXPECT_CALL(*mockUSBEndpointIn, Open).WillOnce(testing::Return(Status::Success));
    EXPECT_CALL(*mockUSBEndpointOut, Open).WillOnce(testing::Return(Status::Success));

    testing::Sequence seq;
    EXPECT_CALL(*mockUSBEndpointOut, Write(testing::_, testing::_))
        .InSequence(seq)
        .WillOnce(testing::Invoke([](const uint8_t *inBuffer, size_t) {
            EXPECT_EQ(inBuffer[0], 0x80);
            EXPECT_EQ(inBuffer[1], 0x02);
            return Status::Success;
        }));
    EXPECT_CALL(*mockUSBEndpointIn, Read(testing::_, testing::_, testing::_))
        .InSequence(seq)
        .WillOnce(testing::Return(Status::Timeout));
    EXPECT_CALL(*mockUSBEndpointOut, Write(testing::_, testing::_))
        .InSequence(seq)
        .WillOnce(testing::Invoke([](const uint8_t *inBuffer, size_t) {
            EXPECT_EQ(inBuffer[0], 0x80);
            EXPECT_EQ(inBuffer[1], 0x04);
            return Status::Success;
        }));
    // The enable-vibration subcommand must not overtake the handshake reply.
    EXPECT_CALL(*mockUSBEndpointIn, Read(testing::_, testing::_, testing::_))
        .InSequence(seq)
        .WillOnce(testing::Return(Status::Timeout));
    EXPECT_CALL(*mockUSBEndpointOut, Write(testing::_, 12))
        .InSequence(seq)
        .WillOnce(testing::Invoke([](const uint8_t *inBuffer, size_t) {
            EXPECT_EQ(inBuffer[0], 0x01);
            EXPECT_EQ(inBuffer[10], 0x48);
            EXPECT_EQ(inBuffer[11], 0x01);
            return Status::Success;
        }));
    EXPECT_CALL(*mockUSBEndpointIn, Read(testing::_, testing::_, testing::_))
        .InSequence(seq)
        .WillOnce(testing::Return(Status::Timeout));
    EXPECT_CALL(*mockUSBEndpointOut, Write(testing::_, 12))
        .InSequence(seq)
        .WillOnce(testing::Invoke([](const uint8_t *inBuffer, size_t) {
            EXPECT_EQ(inBuffer[0], 0x01);
            EXPECT_EQ(inBuffer[10], 0x40);
            EXPECT_EQ(inBuffer[11], 0x01);
            return Status::Success;
        }));

    SwitchController controller(std::make_unique<MockDevice>(0x057e, 0x2009, std::make_unique<MockUSBInterface>(std::move(mockUSBEndpointIn), std::move(mockUSBEndpointOut))), config, std::make_unique<MockLogger>());
    EXPECT_EQ(controller.Initialize(), Status::Success);
}

TEST(Controller, test_switch_rumble_full_scale)
{
    ControllerConfig config;
    MockUSBEndpoint *outEndpoint = nullptr;
    auto controller = MakeInitializedController(config, &outEndpoint);

    EXPECT_TRUE(controller->Support(ControllerFeature::Rumble));

    // Report 0x10, packet counter, then four bytes per actuator, left first. Both bands at full
    // scale on the default frequencies is the documented 00 C9 40 72, idle is 00 01 40 40.
    uint8_t expected[]{0x10, 0x02, 0x00, 0xC9, 0x40, 0x72, 0x00, 0x01, 0x40, 0x40};

    EXPECT_CALL(*outEndpoint, Write(BufferMatches(expected, sizeof(expected)), sizeof(expected)))
        .Times(1)
        .WillOnce(testing::Return(Status::Success));

    EXPECT_EQ(controller->SetRumble(0, RumbleValue{.left = {.amp_low = 1.0f, .amp_high = 1.0f}}), Status::Success);
}

TEST(Controller, test_switch_rumble_follows_the_amplitude_table)
{
    ControllerConfig config;
    MockUSBEndpoint *outEndpoint = nullptr;
    auto controller = MakeInitializedController(config, &outEndpoint);

    /*
        Half amplitude is 501 thousandths, which is step 68 of the pad's own amplitude table -
        not step 50. A linear step would encode 0x65/0x40/0x59 and feel far weaker than asked.
    */
    uint8_t expected[]{0x10, 0x02, 0x00, 0x89, 0x40, 0x62, 0x00, 0x01, 0x40, 0x40};

    EXPECT_CALL(*outEndpoint, Write(BufferMatches(expected, sizeof(expected)), sizeof(expected)))
        .Times(1)
        .WillOnce(testing::Return(Status::Success));

    EXPECT_EQ(controller->SetRumble(0, RumbleValue{.left = {.amp_low = 0.5f, .amp_high = 0.5f}}), Status::Success);
}

TEST(Controller, test_switch_rumble_keeps_bands_frequencies_and_sides_apart)
{
    ControllerConfig config;
    MockUSBEndpoint *outEndpoint = nullptr;
    auto controller = MakeInitializedController(config, &outEndpoint);

    /*
        Left: silent high band, half amplitude low band at 80 Hz (code 0x60, so 0x20 in the low
        byte). Right: full high band at 640 Hz (code 0xC0, so 0x180 split over two bytes).
    */
    uint8_t expected[]{0x10, 0x02, 0x00, 0x01, 0x20, 0x62, 0x80, 0xC9, 0x40, 0x40};

    EXPECT_CALL(*outEndpoint, Write(BufferMatches(expected, sizeof(expected)), sizeof(expected)))
        .Times(1)
        .WillOnce(testing::Return(Status::Success));

    EXPECT_EQ(controller->SetRumble(0, RumbleValue{.left = {.amp_low = 0.5f, .freq_low = 80.0f},
                                                   .right = {.amp_high = 1.0f, .freq_high = 640.0f}}),
              Status::Success);
}

TEST(Controller, test_switch_rumble_clamps_frequencies_to_the_band)
{
    ControllerConfig config;
    MockUSBEndpoint *outEndpoint = nullptr;
    auto controller = MakeInitializedController(config, &outEndpoint);

    uint8_t expected[]{0x10, 0x02, 0xFC, 0x01, 0x00, 0x40, 0x00, 0x01, 0x40, 0x40};

    EXPECT_CALL(*outEndpoint, Write(BufferMatches(expected, sizeof(expected)), sizeof(expected)))
        .Times(1)
        .WillOnce(testing::Return(Status::Success));

    EXPECT_EQ(controller->SetRumble(0, RumbleValue{.left = {.freq_low = 0.0f, .freq_high = 2000.0f}}), Status::Success);
}

TEST(Controller, test_switch_rumble_without_output_endpoint)
{
    ControllerConfig config;
    SwitchController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    EXPECT_EQ(controller.SetRumble(0, RumbleValue{.left = {.amp_low = 1.0f, .amp_high = 1.0f}}), Status::InvalidEndpoint);
    EXPECT_EQ(controller.SetRumble(1, RumbleValue{.left = {.amp_low = 1.0f, .amp_high = 1.0f}}), Status::InvalidIndex);
}

TEST(Controller, test_switch_player_led_uses_the_switch_patterns)
{
    ControllerConfig config;
    MockUSBEndpoint *outEndpoint = nullptr;
    auto controller = MakeInitializedController(config, &outEndpoint);

    EXPECT_TRUE(controller->Support(ControllerFeature::PlayerLed));

    // Subcommand 0x30 behind idle rumble; player 5 is LEDs 1 and 4.
    uint8_t expected[]{0x01, 0x02, 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40, 0x30, 0x09};
    EXPECT_CALL(*outEndpoint, Write(BufferMatches(expected, sizeof(expected)), sizeof(expected)))
        .WillOnce(testing::Return(Status::Success));

    EXPECT_EQ(controller->SetPlayerLed(0, 4), Status::Success);
    EXPECT_EQ(controller->SetPlayerLed(0, 8), Status::InvalidIndex);
}
