#include <gtest/gtest.h>
#include "controllerlib/drivers/BaseController.h"
#include "Config.h"
#include "StdFileManager.h"

using namespace controllerlib;

// CONFIG_FULLPATH_PROJECT is supplied by tests/CMakeLists.txt as an absolute path, so the
// tests work from any build directory. The fallback keeps a hand-run build working.
#ifndef CONFIG_FULLPATH_PROJECT
    #define CONFIG_FULLPATH_PROJECT "../../src/app/config.ini"
#endif

TEST(Configuration, test_load_config_unknown)
{
    syscon::StdFileManager fileManager;
    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x0000, 0x0000, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_EQ(settings.driver, "");
    EXPECT_EQ(settings.profile, "");
    EXPECT_EQ(settings.style.type, syscon::ControllerType::Pro);
    EXPECT_EQ(config.buttons_pin[GamepadButton::X][0], 0);
    EXPECT_EQ(config.buttons_pin[GamepadButton::A][0], 0);
    EXPECT_EQ(config.buttons_pin[GamepadButton::B][0], 0);
    EXPECT_EQ(config.buttons_pin[GamepadButton::Y][0], 0);
}

TEST(Configuration, test_load_config_no_profile)
{
    syscon::StdFileManager fileManager;
    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x054c, 0x0cda, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_EQ(settings.driver, "");
    EXPECT_EQ(settings.profile, "");
    EXPECT_EQ(settings.style.type, syscon::ControllerType::Pro);
    EXPECT_EQ(config.buttons_pin[GamepadButton::X][0], 1);
    EXPECT_EQ(config.buttons_pin[GamepadButton::A][0], 2);
    EXPECT_EQ(config.buttons_pin[GamepadButton::B][0], 3);
    EXPECT_EQ(config.buttons_pin[GamepadButton::Y][0], 4);
}

TEST(Configuration, test_load_config_with_profile_xboxone)
{
    syscon::StdFileManager fileManager;
    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x045e, 0x02dd, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_EQ(settings.driver, "xboxone");
    EXPECT_EQ(settings.profile, "xboxone");
    EXPECT_EQ(settings.style.type, syscon::ControllerType::Pro);
    EXPECT_EQ(config.buttons_pin[GamepadButton::X][0], 4);
    EXPECT_EQ(config.buttons_pin[GamepadButton::A][0], 2);
    EXPECT_EQ(config.buttons_pin[GamepadButton::B][0], 1);
    EXPECT_EQ(config.buttons_pin[GamepadButton::Y][0], 3);
    EXPECT_EQ(config.simulate_combos[0].button_simulated, GamepadButton::Capture);
    EXPECT_EQ(config.simulate_combos[1].button_simulated, GamepadButton::Home);
    EXPECT_EQ(config.simulate_combos[2].button_simulated, GamepadButton::None);
}

TEST(Configuration, test_load_config_xbox_wireless_adapter)
{
    for (uint16_t product_id : {0x02e6, 0x02fe})
    {
        syscon::StdFileManager fileManager;
        std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x045e, product_id, false, "");
        ASSERT_TRUE(loaded);
        const syscon::ControllerSettings &settings = *loaded;
        const ControllerConfig &config = settings.controller;

        EXPECT_EQ(settings.driver, "xboxadapter");
        EXPECT_EQ(settings.profile, "xboxadapter");
        EXPECT_EQ(config.buttons_pin[GamepadButton::A][0], 2);
        EXPECT_EQ(config.buttons_pin[GamepadButton::B][0], 1);
        EXPECT_EQ(config.buttons_pin[GamepadButton::Home][0], 12);
    }
}

TEST(Configuration, test_load_config_with_profile_wii)
{
    syscon::StdFileManager fileManager;
    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x057e, 0x0337, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_EQ(settings.driver, "wii");
    EXPECT_EQ(settings.profile, "wii");
    EXPECT_EQ(config.buttons_pin[GamepadButton::L][0], 0);
    EXPECT_EQ(config.buttons_pin[GamepadButton::R][0], 10);
    EXPECT_EQ(config.buttons_pin[GamepadButton::ZL][0], 12);
    EXPECT_EQ(config.buttons_analog[GamepadButton::ZL].bind, AnalogAxis::Z);
    EXPECT_EQ(config.buttons_pin[GamepadButton::ZR][0], 11);
    EXPECT_EQ(config.buttons_analog[GamepadButton::ZR].bind, AnalogAxis::Rz);
}

TEST(Configuration, test_load_config_with_profile_sinput)
{
    syscon::StdFileManager fileManager;
    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x2e8a, 0x10df, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_EQ(settings.driver, "sinput");
    EXPECT_EQ(settings.profile, "sinput");
    EXPECT_EQ(config.buttons_pin[GamepadButton::B][0], 1);
    EXPECT_EQ(config.buttons_pin[GamepadButton::A][0], 2);
    EXPECT_EQ(config.buttons_pin[GamepadButton::Y][0], 3);
    EXPECT_EQ(config.buttons_pin[GamepadButton::X][0], 4);

    // ZL/ZR take the digital bit and the analog trigger, so either kind of device works.
    EXPECT_EQ(config.buttons_pin[GamepadButton::ZL][0], 9);
    EXPECT_EQ(config.buttons_analog[GamepadButton::ZL].bind, AnalogAxis::Rx);
    EXPECT_EQ(config.buttons_pin[GamepadButton::ZR][0], 10);
    EXPECT_EQ(config.buttons_analog[GamepadButton::ZR].bind, AnalogAxis::Ry);
}
TEST(Configuration, test_load_config_vibration_template_dualshock4)
{
    syscon::StdFileManager fileManager;

    // DualShock 4 v2. These assertions track the shipped config.ini and have to be updated
    // with it; the parser itself is covered in tests/core/test_rumble_template.cpp.
    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x054c, 0x09cc, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_EQ(settings.profile, "dualshock4");
    EXPECT_TRUE(config.rumble.IsValid());
    EXPECT_EQ(config.rumble.packet_size, 32);
    EXPECT_EQ(config.rumble.packet[0], 0x05);
    EXPECT_EQ(config.rumble.packet[0], 0x05);
    EXPECT_EQ(config.rumble.packet[1], 0x01);
    EXPECT_EQ(config.rumble.high.offset, 4);
    EXPECT_EQ(config.rumble.high.size, 1);
    EXPECT_EQ(config.rumble.low.offset, 5);
    EXPECT_EQ(config.rumble.low.size, 1);
}

TEST(Configuration, test_load_config_vibration_template_stadia)
{
    syscon::StdFileManager fileManager;

    // Google Stadia, whose template sits in its own VID/PID section.
    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x18d1, 0x9400, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_TRUE(config.rumble.IsValid());
    EXPECT_EQ(config.rumble.packet_size, 5);
    EXPECT_EQ(config.rumble.packet[0], 0x05);
    EXPECT_EQ(config.rumble.low.offset, 1);
    EXPECT_EQ(config.rumble.low.size, 2);
    EXPECT_TRUE(config.rumble.low.little_endian);
}

TEST(Configuration, test_load_config_vibration_template_dualsense)
{
    syscon::StdFileManager fileManager;

    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x054c, 0x0ce6, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_EQ(settings.profile, "dualsense5");
    EXPECT_EQ(config.rumble.packet_size, 63);
    EXPECT_EQ(config.rumble.packet[0], 0x02);
    EXPECT_EQ(config.rumble.packet[1], 0x03);
    EXPECT_EQ(config.rumble.high.offset, 3);
    EXPECT_EQ(config.rumble.low.offset, 4);
}

TEST(Configuration, test_load_config_vibration_template_gamecube_adapter)
{
    syscon::StdFileManager fileManager;

    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x0079, 0x1846, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_EQ(config.rumble.packet_size, 2);
    EXPECT_EQ(config.rumble.high.offset, 0);
    EXPECT_EQ(config.rumble.low.offset, 1);
}

TEST(Configuration, test_load_config_motorless_stick_on_the_dualshock4_profile)
{
    syscon::StdFileManager fileManager;

    // Qanba Obsidian: an arcade stick that shares the dualshock4 profile, so the profile must
    // not be the thing that carries the rumble report.
    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x2c22, 0x2300, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_EQ(settings.profile, "dualshock4");
    EXPECT_FALSE(config.rumble.IsValid());
}

TEST(Configuration, test_load_config_without_vibration_template)
{
    syscon::StdFileManager fileManager;

    // A pad with no motors must not claim rumble support.
    std::optional<syscon::ControllerSettings> loaded = syscon::ConfigFile(fileManager, CONFIG_FULLPATH_PROJECT).LoadController(0x0583, 0x2060, false, "");
    ASSERT_TRUE(loaded);
    const syscon::ControllerSettings &settings = *loaded;
    const ControllerConfig &config = settings.controller;

    EXPECT_FALSE(config.rumble.IsValid());
}
