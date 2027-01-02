#include <gtest/gtest.h>
#include "controllerlib/drivers/Dualshock3Controller.h"
#include "mocks/Device.h"
#include "mocks/Logger.h"
#include "mocks/USBEndpoint.h"
#include "mocks/USBInterface.h"
#include <vector>

using namespace controllerlib;

TEST(Controller, test_dualshock3_dpad_right)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    Dualshock3Controller controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    uint8_t buffer[64] = {0x01, 0x00, 0x20, 0x00, 0x00, 0x00, 0x80, 0x80, 0x80, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF,
                          0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xEF, 0x14,
                          0x00, 0x00, 0x00, 0x00, 0x23, 0x18, 0x77, 0x01, 0x1D, 0x02, 0x00, 0x02, 0x00, 0x02, 0x00, 0x02,
                          0x00};
    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);

    EXPECT_TRUE(rawData.buttons[DPAD_RIGHT_BUTTON_ID]);
}

namespace
{
    // Records the LED byte (bits 1-4 are LEDs 1-4) of every output report the driver sends.
    struct Ds3Rig
    {
        std::vector<uint8_t> leds;
        std::vector<uint8_t> left_force;
        std::unique_ptr<Dualshock3Controller> controller;

        Ds3Rig()
        {
            auto in = std::make_unique<MockUSBEndpoint>(IUSBEndpoint::Direction::In);
            auto out = std::make_unique<MockUSBEndpoint>(IUSBEndpoint::Direction::Out);
            EXPECT_CALL(*in, Open).WillOnce(testing::Return(Status::Success));
            EXPECT_CALL(*out, Open).WillOnce(testing::Return(Status::Success));
            auto interface = std::make_unique<MockUSBInterface>(std::move(in), std::move(out));
            EXPECT_CALL(*interface, Open).WillOnce(testing::Return(Status::Success));
            EXPECT_CALL(*interface, ControlTransferOutput(0x21, 0x09, testing::_, 0, testing::_, testing::_))
                .WillRepeatedly(testing::Invoke([this](uint8_t, uint8_t, uint16_t, uint16_t, const void *buffer, uint16_t size) {
                    const uint8_t *bytes = static_cast<const uint8_t *>(buffer);
                    if (size > 9 && bytes[0] == 0x00)
                    {
                        leds.push_back(bytes[9]);
                        left_force.push_back(bytes[4]);
                    }
                    return Status::Success;
                }));

            ControllerConfig config;
            controller = std::make_unique<Dualshock3Controller>(std::make_unique<MockDevice>(0x054c, 0x0268, std::move(interface)), config, std::make_unique<MockLogger>());
            EXPECT_EQ(controller->Initialize(), Status::Success);
        }
    };
} // namespace

TEST(Controller, test_dualshock3_player_led_follows_the_ps3_numbering)
{
    Ds3Rig rig;
    EXPECT_TRUE(rig.controller->Support(ControllerFeature::PlayerLed));

    EXPECT_EQ(rig.controller->SetPlayerLed(0, 1), Status::Success);
    EXPECT_EQ(rig.controller->SetPlayerLed(0, 4), Status::Success);
    EXPECT_EQ(rig.controller->SetPlayerLed(0, 7), Status::Success);
    EXPECT_EQ(rig.controller->SetPlayerLed(0, 8), Status::InvalidIndex);

    // Initialize shows player 1, then players 2, 5 (LEDs 4+1) and 8 (LEDs 4+3+1).
    EXPECT_EQ(rig.leds, (std::vector<uint8_t>{0x02, 0x04, 0x12, 0x1A}));
}

TEST(Controller, test_dualshock3_rumble_keeps_the_player_led)
{
    Ds3Rig rig;
    EXPECT_EQ(rig.controller->SetPlayerLed(0, 2), Status::Success);
    EXPECT_EQ(rig.controller->SetRumble(0, RumbleValue{.left = {.amp_low = 1.0f}}), Status::Success);

    EXPECT_EQ(rig.leds.back(), 0x08);
    EXPECT_EQ(rig.left_force.back(), 0xFF);
}
