/*
    The rules ConfigFile::LoadController and LoadGlobal apply on top of plain parsing:
    how simulate_ combos combine across layers, what a syntax error costs, and which
    values are refused instead of being wrapped into their field.
*/
#include <gtest/gtest.h>

#include "Config.h"
#include "mocks/MemoryFileManager.h"

#include <string>

using namespace controllerlib;

namespace
{
    constexpr const char *kConfigPath = "/config.ini";
    constexpr uint16_t kVendor = 0x1234;
    constexpr uint16_t kProduct = 0x5678;

    struct Loaded
    {
        bool ok;
        ControllerConfig config;
    };

    Loaded LoadController(const std::string &contents)
    {
        MemoryFileManager fileManager(contents);
        std::optional<syscon::ControllerSettings> settings = syscon::ConfigFile(fileManager, kConfigPath).LoadController(kVendor, kProduct, false, "");
        return Loaded{settings.has_value(), settings.value_or(syscon::ControllerSettings{}).controller};
    }

    syscon::GlobalConfig LoadGlobal(const std::string &contents)
    {
        MemoryFileManager fileManager(contents);
        std::optional<syscon::GlobalConfig> config = syscon::ConfigFile(fileManager, kConfigPath).LoadGlobal();
        EXPECT_TRUE(config.has_value());
        return config.value_or(syscon::GlobalConfig{});
    }

    int ComboCount(const ControllerConfig &config)
    {
        int count = 0;
        while (count < MaxCombos && config.simulate_combos[count].button_simulated != GamepadButton::None)
            count++;
        return count;
    }
} // namespace

TEST(ConfigRules, test_single_button_combo)
{
    Loaded loaded = LoadController("[default]\nsimulate_home=minus\n");

    ASSERT_TRUE(loaded.ok);
    ASSERT_EQ(ComboCount(loaded.config), 1);
    EXPECT_EQ(loaded.config.simulate_combos[0].button_simulated, GamepadButton::Home);
    EXPECT_EQ(loaded.config.simulate_combos[0].buttons[0], GamepadButton::Minus);
    EXPECT_EQ(loaded.config.simulate_combos[0].buttons[1], GamepadButton::None);
}

TEST(ConfigRules, test_vidpid_combo_replaces_default_one)
{
    Loaded loaded = LoadController(
        "[default]\nsimulate_home=minus+dpad_down\nsimulate_capture=minus+dpad_up\n"
        "[1234-5678]\nsimulate_home=plus\n");

    ASSERT_EQ(ComboCount(loaded.config), 2);
    EXPECT_EQ(loaded.config.simulate_combos[0].button_simulated, GamepadButton::Home);
    EXPECT_EQ(loaded.config.simulate_combos[0].buttons[0], GamepadButton::Plus);
    EXPECT_EQ(loaded.config.simulate_combos[0].buttons[1], GamepadButton::None);
    EXPECT_EQ(loaded.config.simulate_combos[1].button_simulated, GamepadButton::Capture);
}

TEST(ConfigRules, test_empty_combo_removes_it_and_keeps_the_rest_packed)
{
    Loaded loaded = LoadController(
        "[default]\nsimulate_home=minus+dpad_down\nsimulate_capture=minus+dpad_up\n"
        "[1234-5678]\nsimulate_home=\n");

    ASSERT_EQ(ComboCount(loaded.config), 1);
    EXPECT_EQ(loaded.config.simulate_combos[0].button_simulated, GamepadButton::Capture);
}

TEST(ConfigRules, test_vidpid_combo_is_not_added_twice_with_a_profile)
{
    // [vid-pid] is parsed twice when it names a profile, so it can override the profile.
    Loaded loaded = LoadController(
        "[myprofile]\nB=1\n"
        "[1234-5678]\nprofile=myprofile\nsimulate_home=plus+minus\n");

    EXPECT_EQ(ComboCount(loaded.config), 1);
}

TEST(ConfigRules, test_invalid_combo_is_ignored)
{
    Loaded loaded = LoadController("[default]\nsimulate_home=minus+nosuchbutton\n");

    EXPECT_EQ(ComboCount(loaded.config), 0);
}

TEST(ConfigRules, test_syntax_error_does_not_drop_the_vidpid_section)
{
    Loaded loaded = LoadController(
        "[default]\nB=7\nthis line has no equals sign\n"
        "[1234-5678]\nA=3\n");

    EXPECT_TRUE(loaded.ok);
    EXPECT_EQ(loaded.config.buttons_pin[GamepadButton::B][0], 7);
    EXPECT_EQ(loaded.config.buttons_pin[GamepadButton::A][0], 3);
}

TEST(ConfigRules, test_missing_profile_still_applies_the_vidpid_section)
{
    Loaded loaded = LoadController("[1234-5678]\nprofile=doesnotexist\nA=3\n");

    EXPECT_TRUE(loaded.ok);
    EXPECT_EQ(loaded.config.buttons_pin[GamepadButton::A][0], 3);
}

TEST(ConfigRules, test_out_of_range_analog_values_are_refused)
{
    Loaded loaded = LoadController(
        "[default]\ndeadzone_x=100\ndeadzone_y=25\nfactor_x=300\nfactor_y=150\n");

    EXPECT_EQ(loaded.config.analog_deadzone_percent[AnalogAxis::X], 0);
    EXPECT_EQ(loaded.config.analog_deadzone_percent[AnalogAxis::Y], 25);
    EXPECT_EQ(loaded.config.analog_factor_percent[AnalogAxis::X], 100);
    EXPECT_EQ(loaded.config.analog_factor_percent[AnalogAxis::Y], 150);
}

TEST(ConfigRules, test_out_of_range_global_values_keep_their_default)
{
    syscon::GlobalConfig config = LoadGlobal(
        "[global]\npolling_thread_priority=99\ndiscovery_mode=5\nnetwork_controller_port=70000\n");

    const syscon::GlobalConfig defaults;
    EXPECT_EQ(config.polling_thread_priority, defaults.polling_thread_priority);
    EXPECT_EQ(config.discovery_mode, defaults.discovery_mode);
    EXPECT_EQ(config.network_controller_port, defaults.network_controller_port);
}

TEST(ConfigRules, test_in_range_global_values_are_taken)
{
    syscon::GlobalConfig config = LoadGlobal(
        "[global]\npolling_thread_priority=30\ndiscovery_mode=2\n");

    EXPECT_EQ(config.polling_thread_priority, 30);
    EXPECT_EQ(config.discovery_mode, syscon::DiscoveryMode::VidPid);
}

TEST(ConfigRules, test_discovery_vidpid_without_a_dash_is_skipped)
{
    syscon::GlobalConfig config = LoadGlobal("[global]\ndiscovery_vidpid=054c,0f0d-0088,054c-*\n");

    ASSERT_EQ(config.discovery_vidpid.size(), 2u);
    EXPECT_EQ(config.discovery_vidpid[0].vid, 0x0f0d);
    EXPECT_EQ(config.discovery_vidpid[0].pid, 0x0088);
    EXPECT_EQ(config.discovery_vidpid[1].vid, 0x054c);
    EXPECT_EQ(config.discovery_vidpid[1].pid, 0x0000);
}

TEST(ConfigRules, test_discovery_exclude_vidpid_is_parsed_apart_from_discovery_vidpid)
{
    syscon::GlobalConfig config = LoadGlobal("[global]\ndiscovery_vidpid=054c-*\ndiscovery_exclude_vidpid=057e-2009,057e,0f0d-*\n");

    ASSERT_EQ(config.discovery_vidpid.size(), 1u);
    ASSERT_EQ(config.discovery_exclude_vidpid.size(), 2u);
    EXPECT_EQ(config.discovery_exclude_vidpid[0], syscon::VidPid(0x057e, 0x2009));
    EXPECT_EQ(config.discovery_exclude_vidpid[1], syscon::VidPid(0x0f0d, 0x0000));
}

TEST(ConfigRules, test_discovery_exclude_vidpid_defaults_to_every_nintendo_device)
{
    syscon::GlobalConfig config = LoadGlobal("[global]\ndiscovery_mode=0\n");

    ASSERT_EQ(config.discovery_exclude_vidpid.size(), 1u);
    EXPECT_TRUE(config.discovery_exclude_vidpid[0].Matches(0x057e, 0x2009));
    EXPECT_TRUE(config.discovery_exclude_vidpid[0].Matches(0x057e, 0x0337));
    EXPECT_FALSE(config.discovery_exclude_vidpid[0].Matches(0x054c, 0x05c4));
}

TEST(ConfigRules, test_discovery_exclude_vidpid_replaces_the_default)
{
    syscon::GlobalConfig config = LoadGlobal("[global]\ndiscovery_exclude_vidpid=057e-2009\n");

    ASSERT_EQ(config.discovery_exclude_vidpid.size(), 1u);
    EXPECT_EQ(config.discovery_exclude_vidpid[0], syscon::VidPid(0x057e, 0x2009));
}

TEST(ConfigRules, test_discovery_exclude_vidpid_empty_excludes_nothing)
{
    syscon::GlobalConfig config = LoadGlobal("[global]\ndiscovery_exclude_vidpid=\n");

    EXPECT_TRUE(config.discovery_exclude_vidpid.empty());
}

TEST(ConfigRules, test_vidpid_wildcard_matches_every_product_of_the_vendor)
{
    const syscon::VidPid exact("057e-2009");
    const syscon::VidPid vendor("057e-*");

    EXPECT_TRUE(exact.Matches(0x057e, 0x2009));
    EXPECT_FALSE(exact.Matches(0x057e, 0x2069));
    EXPECT_FALSE(exact.Matches(0x045e, 0x2009));

    EXPECT_TRUE(vendor.Matches(0x057e, 0x2009));
    EXPECT_TRUE(vendor.Matches(0x057e, 0x2069));
    EXPECT_FALSE(vendor.Matches(0x045e, 0x2009));
}

TEST(ConfigRules, test_stick_direction_follows_a_button)
{
    Loaded loaded = LoadController("[default]\nrstick_up=-Rz\nZR=Ry\n[1234-5678]\nrstick_up=ZR\n");

    ASSERT_TRUE(loaded.ok);
    EXPECT_EQ(loaded.config.stick_source[GamepadButton::RightStickUp], GamepadButton::ZR);
    EXPECT_EQ(loaded.config.buttons_analog[GamepadButton::RightStickUp].bind, AnalogAxis::Unknown);
    EXPECT_EQ(loaded.config.buttons_analog[GamepadButton::ZR].bind, AnalogAxis::Ry);
}

TEST(ConfigRules, test_button_cannot_follow_a_button)
{
    Loaded loaded = LoadController("[default]\nA=ZR\n");

    ASSERT_TRUE(loaded.ok);
    EXPECT_EQ(loaded.config.stick_source[GamepadButton::A], GamepadButton::None);
}

TEST(ConfigRules, test_x_names_the_axis_in_a_stick_binding)
{
    Loaded loaded = LoadController("[default]\nrstick_up=X\n");

    ASSERT_TRUE(loaded.ok);
    EXPECT_EQ(loaded.config.buttons_analog[GamepadButton::RightStickUp].bind, AnalogAxis::X);
    EXPECT_EQ(loaded.config.stick_source[GamepadButton::RightStickUp], GamepadButton::None);
}

TEST(ConfigRules, test_preset_applies_over_the_controller_section)
{
    Loaded loaded = LoadController("[global]\npreset=racing\n[default]\nrstick_up=-Rz\n[1234-5678]\nrstick_up=-Ry\n[racing]\nrstick_up=ZR\n");

    ASSERT_TRUE(loaded.ok);
    EXPECT_EQ(loaded.config.stick_source[GamepadButton::RightStickUp], GamepadButton::ZR);
}

TEST(ConfigRules, test_preset_none_applies_nothing)
{
    Loaded loaded = LoadController("[global]\npreset=none\n[default]\nrstick_up=-Rz\n[none]\nrstick_up=ZR\n");

    ASSERT_TRUE(loaded.ok);
    EXPECT_EQ(loaded.config.stick_source[GamepadButton::RightStickUp], GamepadButton::None);
    EXPECT_EQ(loaded.config.buttons_analog[GamepadButton::RightStickUp].bind, AnalogAxis::Rz);
}

TEST(ConfigRules, test_global_preset_is_read)
{
    EXPECT_EQ(LoadGlobal("[global]\npreset=Racing\n").preset, "racing");
    EXPECT_EQ(LoadGlobal("[global]\npreset=none\n").preset, "");
}

TEST(ConfigRules, test_rumble_strength_per_controller)
{
    EXPECT_EQ(LoadController("[default]\n").config.rumble_strength_percent, 100);
    EXPECT_EQ(LoadController("[default]\nrumble_strength=50\n[1234-5678]\nrumble_strength=250\n").config.rumble_strength_percent, 250);
}

TEST(ConfigRules, test_rumble_strength_out_of_range_is_refused)
{
    EXPECT_EQ(LoadController("[default]\nrumble_strength=150\n[1234-5678]\nrumble_strength=401\n").config.rumble_strength_percent, 150);
}
