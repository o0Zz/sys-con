#include "gmock/gmock.h"
#include "controllerlib/drivers/BaseController.h"
#include "mocks/Device.h"
#include "mocks/Logger.h"

using namespace controllerlib;

/* --------------------------- Test setup --------------------------- */

class MockBaseController : public BaseController
{
public:
    MockBaseController(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, std::unique_ptr<ILogger> &&logger) : BaseController(std::move(device), config, std::move(logger)) {}
    Status ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx) override { return Status::Success; }
    using BaseController::MapRawInputToNormalized; // Move protected method to public for testing
};

/* --------------------------- Tests --------------------------- */

TEST(BaseController, test_input_binding_basis)
{
    NormalizedButtonData normalizedData{};

    ControllerConfig config;
    config.buttons_pin[GamepadButton::X][0] = 1;
    config.buttons_pin[GamepadButton::Y][0] = 2;
    config.buttons_pin[GamepadButton::A][0] = 3;
    config.buttons_pin[GamepadButton::B][0] = 4;
    config.buttons_pin[GamepadButton::RightStickClick][0] = 15;
    config.buttons_analog[GamepadButton::LeftStickLeft].bind = AnalogAxis::X;
    config.buttons_analog[GamepadButton::LeftStickLeft].sign = -1.0f;
    config.buttons_analog[GamepadButton::LeftStickRight].bind = AnalogAxis::X;
    config.buttons_analog[GamepadButton::LeftStickRight].sign = +1.0f;
    config.buttons_analog[GamepadButton::LeftStickUp].bind = AnalogAxis::Y;
    config.buttons_analog[GamepadButton::LeftStickUp].sign = -1.0f;
    config.buttons_analog[GamepadButton::LeftStickDown].bind = AnalogAxis::Y;
    config.buttons_analog[GamepadButton::LeftStickDown].sign = +1.0f;

    RawInputData inputData;
    inputData.buttons[1] = true;
    inputData.buttons[3] = true;
    inputData.buttons[15] = true;
    inputData.analog[AnalogAxis::X] = 0.5f;  // Right
    inputData.analog[AnalogAxis::Y] = -0.5f; // Up: drivers report +Y down, as HID does

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_TRUE(normalizedData.buttons[GamepadButton::X]);
    EXPECT_FALSE(normalizedData.buttons[GamepadButton::Y]);
    EXPECT_TRUE(normalizedData.buttons[GamepadButton::A]);
    EXPECT_FALSE(normalizedData.buttons[GamepadButton::B]);
    EXPECT_FLOAT_EQ(normalizedData.sticks[0].axis_x, 0.5f);
    EXPECT_FLOAT_EQ(normalizedData.sticks[0].axis_y, -0.5f);
    EXPECT_TRUE(normalizedData.buttons[GamepadButton::RightStickClick]);
}

TEST(BaseController, test_input_deadzone)
{
    NormalizedButtonData normalizedData{};

    ControllerConfig config;
    config.buttons_analog[GamepadButton::LeftStickLeft].bind = AnalogAxis::X;
    config.buttons_analog[GamepadButton::LeftStickLeft].sign = -1.0f;
    config.buttons_analog[GamepadButton::LeftStickRight].bind = AnalogAxis::X;
    config.buttons_analog[GamepadButton::LeftStickRight].sign = +1.0f;
    config.buttons_analog[GamepadButton::LeftStickUp].bind = AnalogAxis::Y;
    config.buttons_analog[GamepadButton::LeftStickUp].sign = -1.0f;
    config.buttons_analog[GamepadButton::LeftStickDown].bind = AnalogAxis::Y;
    config.buttons_analog[GamepadButton::LeftStickDown].sign = +1.0f;

    config.analog_deadzone_percent[AnalogAxis::X] = 10;
    config.analog_deadzone_percent[AnalogAxis::Y] = 10;

    RawInputData inputData;
    inputData.analog[AnalogAxis::X] = 0.1f;
    inputData.analog[AnalogAxis::Y] = 0.2f;

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FLOAT_EQ(normalizedData.sticks[0].axis_x, 0.0f);
    EXPECT_NEAR(normalizedData.sticks[0].axis_y, 0.11f, 0.01f);
}

TEST(BaseController, test_input_factor)
{
    NormalizedButtonData normalizedData{};

    ControllerConfig config;
    config.buttons_analog[GamepadButton::LeftStickLeft].bind = AnalogAxis::X;
    config.buttons_analog[GamepadButton::LeftStickLeft].sign = -1.0f;
    config.buttons_analog[GamepadButton::LeftStickRight].bind = AnalogAxis::X;
    config.buttons_analog[GamepadButton::LeftStickRight].sign = +1.0f;
    config.buttons_analog[GamepadButton::LeftStickUp].bind = AnalogAxis::Y;
    config.buttons_analog[GamepadButton::LeftStickUp].sign = -1.0f;
    config.buttons_analog[GamepadButton::LeftStickDown].bind = AnalogAxis::Y;
    config.buttons_analog[GamepadButton::LeftStickDown].sign = +1.0f;

    config.analog_factor_percent[AnalogAxis::X] = 110;
    config.analog_factor_percent[AnalogAxis::Y] = 120;

    RawInputData inputData;
    inputData.analog[AnalogAxis::X] = 0.9f;
    inputData.analog[AnalogAxis::Y] = 0.9f;

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_NEAR(normalizedData.sticks[0].axis_x, 0.99f, 0.01f);
    EXPECT_FLOAT_EQ(normalizedData.sticks[0].axis_y, 1.0f);
}

TEST(BaseController, test_input_simulate_home_capture)
{
    NormalizedButtonData normalizedData{};

    ControllerConfig config;
    config.buttons_pin[GamepadButton::X][0] = 1;
    config.buttons_pin[GamepadButton::Y][0] = 2;
    config.buttons_pin[GamepadButton::A][0] = 3;
    config.buttons_pin[GamepadButton::B][0] = 4;
    config.simulate_combos[0].button_simulated = GamepadButton::Home;
    config.simulate_combos[0].buttons[0] = GamepadButton::X;
    config.simulate_combos[0].buttons[1] = GamepadButton::Y;
    config.simulate_combos[1].button_simulated = GamepadButton::Capture;
    config.simulate_combos[1].buttons[0] = GamepadButton::A;
    config.simulate_combos[1].buttons[1] = GamepadButton::B;

    RawInputData inputData;
    inputData.buttons[1] = true;
    inputData.buttons[2] = true;
    inputData.buttons[3] = true;
    inputData.buttons[4] = true;

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FALSE(normalizedData.buttons[GamepadButton::X]);
    EXPECT_FALSE(normalizedData.buttons[GamepadButton::A]);
    EXPECT_FALSE(normalizedData.buttons[GamepadButton::Y]);
    EXPECT_FALSE(normalizedData.buttons[GamepadButton::B]);
    EXPECT_TRUE(normalizedData.buttons[GamepadButton::Home]);
    EXPECT_TRUE(normalizedData.buttons[GamepadButton::Capture]);
}

TEST(BaseController, test_input_simulate_single_button)
{
    NormalizedButtonData normalizedData{};

    ControllerConfig config;
    config.buttons_pin[GamepadButton::ZL][0] = 1;
    config.simulate_combos[0].button_simulated = GamepadButton::RightStickClick;
    config.simulate_combos[0].buttons[0] = GamepadButton::ZL;

    RawInputData inputData;
    inputData.buttons[1] = true;

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FALSE(normalizedData.buttons[GamepadButton::ZL]);
    EXPECT_TRUE(normalizedData.buttons[GamepadButton::RightStickClick]);
}

TEST(BaseController, test_input_stick_by_buttons)
{
    NormalizedButtonData normalizedData{};

    ControllerConfig config;
    config.buttons_pin[GamepadButton::LeftStickLeft][0] = 1;
    config.buttons_pin[GamepadButton::LeftStickDown][0] = 2;
    config.buttons_pin[GamepadButton::RightStickRight][0] = 3;
    config.buttons_pin[GamepadButton::RightStickUp][0] = 4;

    RawInputData inputData;
    inputData.buttons[1] = true;
    inputData.buttons[2] = true;
    inputData.buttons[3] = true;
    inputData.buttons[4] = true;

    inputData.analog[AnalogAxis::X] = 0.0f;
    inputData.analog[AnalogAxis::Y] = 0.0f;

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    // axis_y is +Y down until the platform flips it: LSTICK_DOWN is positive, RSTICK_UP negative.
    EXPECT_FLOAT_EQ(normalizedData.sticks[0].axis_x, -1.0f);
    EXPECT_FLOAT_EQ(normalizedData.sticks[0].axis_y, 1.0f);

    EXPECT_FLOAT_EQ(normalizedData.sticks[1].axis_x, 1.0f);
    EXPECT_FLOAT_EQ(normalizedData.sticks[1].axis_y, -1.0f);
}

TEST(BaseController, test_input_multiple_pin)
{
    NormalizedButtonData normalizedData{};

    ControllerConfig config;
    config.buttons_pin[GamepadButton::X][0] = 1;
    config.buttons_pin[GamepadButton::X][1] = 2;

    RawInputData inputData;
    inputData.buttons[2] = true;

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_TRUE(normalizedData.buttons[GamepadButton::X]);
}

TEST(BaseController, test_input_complex_combination)
{
    NormalizedButtonData normalizedData{};

    ControllerConfig config;

    config.buttons_pin[GamepadButton::A][0] = 2;
    config.buttons_pin[GamepadButton::X][0] = DPAD_UP_BUTTON_ID;

    config.buttons_pin[GamepadButton::DpadUp][0] = DPAD_UP_BUTTON_ID;
    config.buttons_pin[GamepadButton::DpadDown][0] = DPAD_DOWN_BUTTON_ID;
    config.buttons_pin[GamepadButton::DpadRight][0] = DPAD_RIGHT_BUTTON_ID;
    config.buttons_pin[GamepadButton::DpadLeft][0] = DPAD_LEFT_BUTTON_ID;

    config.buttons_analog[GamepadButton::Y].bind = AnalogAxis::X;
    config.buttons_analog[GamepadButton::Y].sign = -1.0f;

    config.buttons_pin[GamepadButton::L][0] = 1;
    config.buttons_pin[GamepadButton::L][1] = 2;

    config.buttons_pin[GamepadButton::R][0] = DPAD_RIGHT_BUTTON_ID;

    config.simulate_combos[0].button_simulated = GamepadButton::Home;
    config.simulate_combos[0].buttons[0] = GamepadButton::X;
    config.simulate_combos[0].buttons[1] = GamepadButton::Y;
    config.simulate_combos[1].button_simulated = GamepadButton::Capture;
    config.simulate_combos[1].buttons[0] = GamepadButton::L;
    config.simulate_combos[1].buttons[1] = GamepadButton::R;

    config.buttons_analog_used = true;

    config.buttons_analog[GamepadButton::LeftStickLeft].bind = AnalogAxis::X;
    config.buttons_analog[GamepadButton::LeftStickLeft].sign = -1.0f;
    config.buttons_analog[GamepadButton::LeftStickRight].bind = AnalogAxis::X;
    config.buttons_analog[GamepadButton::LeftStickRight].sign = +1.0f;

    config.buttons_analog[GamepadButton::LeftStickUp].bind = AnalogAxis::Y;
    config.buttons_analog[GamepadButton::LeftStickUp].sign = -1.0f;
    config.buttons_analog[GamepadButton::LeftStickDown].bind = AnalogAxis::Y;
    config.buttons_analog[GamepadButton::LeftStickDown].sign = +1.0f;

    RawInputData inputData;
    inputData.analog[AnalogAxis::X] = -0.5f;
    inputData.buttons[2] = true;
    inputData.buttons[DPAD_UP_BUTTON_ID] = true;
    inputData.buttons[DPAD_RIGHT_BUTTON_ID] = true;
    // inputData.buttons[2] = true;
    // L linked to A
    // R linked to DPAD_RIGHT
    // L+R will simulate CAPTURE

    // DPAD_UP is alias of X
    // axis_x(0.5) will generate a LSTICK_LEFT
    // LSTICK_LEFT will enable Y
    // X+Y will simulate HOME

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FALSE(normalizedData.buttons[GamepadButton::X]);
    EXPECT_FALSE(normalizedData.buttons[GamepadButton::Y]);
    EXPECT_TRUE(normalizedData.buttons[GamepadButton::Home]);
    EXPECT_TRUE(normalizedData.buttons[GamepadButton::Capture]);
    EXPECT_TRUE(normalizedData.buttons[GamepadButton::DpadUp]);
    EXPECT_TRUE(normalizedData.buttons[GamepadButton::DpadRight]);
    EXPECT_FLOAT_EQ(normalizedData.sticks[0].axis_x, -0.5f);
}

namespace
{
    ControllerConfig RacingConfig()
    {
        ControllerConfig config;
        config.buttons_analog_used = true;
        config.buttons_analog[GamepadButton::ZR] = {+1.0f, AnalogAxis::Ry};
        config.buttons_analog[GamepadButton::ZL] = {+1.0f, AnalogAxis::Rx};
        config.stick_source[GamepadButton::RightStickUp] = GamepadButton::ZR;
        config.stick_source[GamepadButton::RightStickDown] = GamepadButton::ZL;
        return config;
    }
} // namespace

TEST(BaseController, test_stick_follows_trigger_travel)
{
    NormalizedButtonData normalizedData{};
    RawInputData inputData;
    inputData.analog[AnalogAxis::Ry] = 0.0f;  // Half pressed
    inputData.analog[AnalogAxis::Rx] = -1.0f; // Released

    MockBaseController controller(std::make_unique<MockDevice>(), RacingConfig(), std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FLOAT_EQ(normalizedData.sticks[1].axis_y, -0.5f); // Up, in the HID convention
    EXPECT_FALSE(normalizedData.buttons[GamepadButton::ZR]);
    EXPECT_FALSE(normalizedData.buttons[GamepadButton::ZL]);
}

TEST(BaseController, test_released_trigger_leaves_the_stick_centred)
{
    NormalizedButtonData normalizedData{};
    RawInputData inputData;
    inputData.analog[AnalogAxis::Ry] = -1.0f;
    inputData.analog[AnalogAxis::Rx] = -1.0f;

    MockBaseController controller(std::make_unique<MockDevice>(), RacingConfig(), std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FLOAT_EQ(normalizedData.sticks[1].axis_y, 0.0f);
}

TEST(BaseController, test_trigger_travel_deadzone_starts_at_release)
{
    NormalizedButtonData normalizedData{};
    ControllerConfig config = RacingConfig();
    config.analog_deadzone_percent[AnalogAxis::Ry] = 10;

    RawInputData inputData;
    inputData.analog[AnalogAxis::Ry] = -0.85f; // 7.5% of the travel
    inputData.analog[AnalogAxis::Rx] = -1.0f;

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);
    EXPECT_FLOAT_EQ(normalizedData.sticks[1].axis_y, 0.0f);

    inputData.analog[AnalogAxis::Ry] = 1.0f;
    controller.MapRawInputToNormalized(inputData, &normalizedData);
    EXPECT_FLOAT_EQ(normalizedData.sticks[1].axis_y, -1.0f);
}

TEST(BaseController, test_stick_follows_a_pin_bound_button)
{
    NormalizedButtonData normalizedData{};
    ControllerConfig config;
    config.buttons_pin[GamepadButton::ZR][0] = 8;
    config.stick_source[GamepadButton::RightStickUp] = GamepadButton::ZR;

    RawInputData inputData;
    inputData.buttons[8] = true;

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FLOAT_EQ(normalizedData.sticks[1].axis_y, -1.0f);
    EXPECT_FALSE(normalizedData.buttons[GamepadButton::ZR]);
}

TEST(BaseController, test_trigger_reports_its_travel_past_the_deadzone)
{
    NormalizedButtonData normalizedData{};
    ControllerConfig config;
    config.buttons_analog_used = true;
    config.buttons_analog[GamepadButton::ZL] = {+1.0f, AnalogAxis::Z};
    config.buttons_analog[GamepadButton::ZR] = {+1.0f, AnalogAxis::Rz};
    config.analog_deadzone_percent[AnalogAxis::Z] = 20;
    config.analog_deadzone_percent[AnalogAxis::Rz] = 20;

    RawInputData inputData;
    inputData.analog[AnalogAxis::Z] = -0.75f; // A GameCube trigger at rest, 12.5% of the travel
    inputData.analog[AnalogAxis::Rz] = 0.2f;  // 60% of the travel

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FLOAT_EQ(normalizedData.trigger_zl, 0.0f);
    EXPECT_FLOAT_EQ(normalizedData.trigger_zr, 0.5f);
}

TEST(BaseController, test_pin_bound_trigger_is_full_travel)
{
    NormalizedButtonData normalizedData{};
    ControllerConfig config;
    config.buttons_pin[GamepadButton::ZR][0] = 8;

    RawInputData inputData;
    inputData.buttons[8] = true;

    MockBaseController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FLOAT_EQ(normalizedData.trigger_zl, 0.0f);
    EXPECT_FLOAT_EQ(normalizedData.trigger_zr, 1.0f);
}

TEST(BaseController, test_trigger_driving_a_stick_reports_no_travel)
{
    NormalizedButtonData normalizedData{};
    RawInputData inputData;
    inputData.analog[AnalogAxis::Ry] = 1.0f;
    inputData.analog[AnalogAxis::Rx] = 1.0f;

    MockBaseController controller(std::make_unique<MockDevice>(), RacingConfig(), std::make_unique<MockLogger>());
    controller.MapRawInputToNormalized(inputData, &normalizedData);

    EXPECT_FLOAT_EQ(normalizedData.trigger_zl, 0.0f);
    EXPECT_FLOAT_EQ(normalizedData.trigger_zr, 0.0f);
}

TEST(BaseController, test_set_mapping_keeps_the_packet_sizes)
{
    ControllerConfig initial;
    initial.input_max_packet_size = 64;
    MockBaseController controller(std::make_unique<MockDevice>(), initial, std::make_unique<MockLogger>());

    ControllerConfig reloaded = RacingConfig();
    reloaded.input_max_packet_size = 32;
    controller.SetMapping(reloaded);

    EXPECT_EQ(controller.GetConfig().input_max_packet_size, 64u);
    EXPECT_EQ(controller.GetConfig().stick_source[GamepadButton::RightStickUp], GamepadButton::ZR);
}
