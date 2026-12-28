#include <gtest/gtest.h>
#include "controllerlib/drivers/NetworkController.h"
#include "mocks/Device.h"
#include "mocks/Logger.h"
#include <cstring>

using namespace controllerlib;

namespace
{
    NetworkPadReport MakeReport()
    {
        NetworkPadReport report{};
        report.magic = NetworkPadReportMagic;
        report.version = NetworkPadReportVersion;
        report.pad_index = 0;
        report.connected = 1;
        return report;
    }

    // The transport hands ParseData a byte buffer, so the tests go through one too rather
    // than passing a struct pointer that would hide a layout mistake.
    void Serialize(const NetworkPadReport &report, uint8_t *out)
    {
        memcpy(out, &report, sizeof(report));
    }
} // namespace

TEST(Controller, test_network_report_is_44_bytes)
{
    // The wire format is shared with tools/networkpad.py, which packs it as '<IBBBBIhhhh6f'.
    // If this changes, that script changes with it.
    EXPECT_EQ(sizeof(NetworkPadReport), 44u);
}

TEST(Controller, test_network_controller_passes_motion_through)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    uint8_t buffer[sizeof(NetworkPadReport)];

    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    NetworkPadReport report = MakeReport();
    report.accel[1] = StandardGravity;
    report.gyro[2] = -1.5f;
    Serialize(report, buffer);

    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);

    EXPECT_TRUE(controller.Support(ControllerFeature::Motion));
    EXPECT_FLOAT_EQ(rawData.motion.accel[0], 0.0f);
    EXPECT_FLOAT_EQ(rawData.motion.accel[1], StandardGravity);
    EXPECT_FLOAT_EQ(rawData.motion.gyro[2], -1.5f);
}

TEST(Controller, test_network_controller_buttons_map_to_identical_pins)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    uint8_t buffer[sizeof(NetworkPadReport)];

    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    NetworkPadReport report = MakeReport();
    report.buttons = (1u << static_cast<uint8_t>(GamepadButton::A)) |
                     (1u << static_cast<uint8_t>(GamepadButton::DpadLeft)) |
                     (1u << static_cast<uint8_t>(GamepadButton::Home));
    Serialize(report, buffer);

    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);

    EXPECT_TRUE(rawData.buttons[static_cast<uint8_t>(GamepadButton::A)]);
    EXPECT_TRUE(rawData.buttons[static_cast<uint8_t>(GamepadButton::DpadLeft)]);
    EXPECT_TRUE(rawData.buttons[static_cast<uint8_t>(GamepadButton::Home)]);

    EXPECT_FALSE(rawData.buttons[static_cast<uint8_t>(GamepadButton::B)]);
    EXPECT_FALSE(rawData.buttons[static_cast<uint8_t>(GamepadButton::DpadRight)]);

    // Bit 0 is GamepadButton::None, which is also PinId::Unmapped: reading it must stay false
    // or every unmapped button in the config would read as pressed.
    EXPECT_FALSE(rawData.buttons[PinId::Unmapped]);
}

TEST(Controller, test_network_controller_bit_zero_never_sets_the_unmapped_pin)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    uint8_t buffer[sizeof(NetworkPadReport)];

    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    NetworkPadReport report = MakeReport();
    report.buttons = 0xFFFFFFFFu; // including bit 0, which a careless sender may well set
    Serialize(report, buffer);

    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);

    EXPECT_FALSE(rawData.buttons[PinId::Unmapped]);
    EXPECT_TRUE(rawData.buttons[static_cast<uint8_t>(GamepadButton::X)]);
    EXPECT_TRUE(rawData.buttons[static_cast<uint8_t>(GamepadButton::Capture)]);
}

TEST(Controller, test_network_controller_sticks_span_the_full_range)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    uint8_t buffer[sizeof(NetworkPadReport)];

    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    NetworkPadReport report = MakeReport();
    report.stick_left_x = -32768;
    report.stick_left_y = 32767;
    report.stick_right_x = 0;
    report.stick_right_y = -32768;
    Serialize(report, buffer);

    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);

    // Left stick is X/Y and right stick Z/Rz, matching the lstick_*/rstick_* bindings that
    // [default] already declares in config.ini.
    EXPECT_FLOAT_EQ(rawData.analog[AnalogAxis::X], -1.0f);
    EXPECT_FLOAT_EQ(rawData.analog[AnalogAxis::Y], -1.0f); // The wire's up is HID's -Y.
    EXPECT_FLOAT_EQ(rawData.analog[AnalogAxis::Z], 0.0f);
    EXPECT_FLOAT_EQ(rawData.analog[AnalogAxis::Rz], 1.0f);
}

TEST(Controller, test_network_controller_rejects_bad_magic)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    uint8_t buffer[sizeof(NetworkPadReport)];

    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    NetworkPadReport report = MakeReport();
    report.magic = 0xDEADBEEF;
    Serialize(report, buffer);

    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::UnexpectedData);
    EXPECT_FALSE(controller.IsControllerConnected(0));
}

TEST(Controller, test_network_controller_rejects_unknown_version)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    uint8_t buffer[sizeof(NetworkPadReport)];

    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    NetworkPadReport report = MakeReport();
    report.version = NetworkPadReportVersion + 1;
    Serialize(report, buffer);

    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::UnexpectedData);
}

TEST(Controller, test_network_controller_rejects_short_datagram)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    uint8_t buffer[sizeof(NetworkPadReport)];

    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    Serialize(MakeReport(), buffer);

    EXPECT_EQ(controller.ParseData(buffer, sizeof(NetworkPadReport) - 1, &rawData, &input_idx), Status::UnexpectedData);
}

TEST(Controller, test_network_controller_starts_disconnected_and_tracks_the_report)
{
    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;
    uint8_t buffer[sizeof(NetworkPadReport)];

    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    // A phantom pad at boot is exactly what starting disconnected avoids.
    EXPECT_FALSE(controller.IsControllerConnected(0));

    NetworkPadReport report = MakeReport();
    Serialize(report, buffer);
    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);
    EXPECT_TRUE(controller.IsControllerConnected(0));

    // connected=0 is how a test simulates an unplug.
    report.connected = 0;
    Serialize(report, buffer);
    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);
    EXPECT_FALSE(controller.IsControllerConnected(0));
}

TEST(Controller, test_network_controller_reports_no_rumble)
{
    ControllerConfig config;
    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    EXPECT_FALSE(controller.Support(ControllerFeature::Rumble));
    EXPECT_EQ(controller.SetRumble(0, RumbleValue{.left = {.amp_low = 1.0f, .amp_high = 1.0f}}), Status::NotImplemented);
}

TEST(Controller, test_network_controller_decodes_a_packet_from_networkpad_py)
{
    /*
        The exact 44 bytes tools/networkpad.py emits for "A held, left stick pushed fully up,
        lying flat (1 m/s^2 up) and spinning at 2 rad/s about Z",
        captured from its struct.pack('<IBBBBIhhhh6f', ...). The script and NetworkPadReport have
        to agree on every offset, and nothing else in the build would notice if they stopped:
        the sender lives outside the C++ world entirely.
    */
    const uint8_t packet[] = {
        0x53, 0x43, 0x4E, 0x50, // magic 'SCNP'
        0x01,                   // version
        0x00,                   // pad_index
        0x01,                   // connected
        0x00,                   // reserved
        0x04, 0x00, 0x00, 0x00, // buttons: bit 2 == GamepadButton::A
        0x00, 0x00,             // stick_left_x = 0
        0xFF, 0x7F,             // stick_left_y = 32767
        0x00, 0x00,             // stick_right_x = 0
        0x00, 0x00,             // stick_right_y = 0
        0x00, 0x00, 0x00, 0x00, // accel[0] = 0.0f
        0x00, 0x00, 0x80, 0x3F, // accel[1] = 1.0f
        0x00, 0x00, 0x00, 0x00, // accel[2] = 0.0f
        0x00, 0x00, 0x00, 0x00, // gyro[0] = 0.0f
        0x00, 0x00, 0x00, 0x00, // gyro[1] = 0.0f
        0x00, 0x00, 0x00, 0x40, // gyro[2] = 2.0f
    };
    ASSERT_EQ(sizeof(packet), sizeof(NetworkPadReport));

    ControllerConfig config;
    RawInputData rawData;
    uint16_t input_idx = 0;

    NetworkController controller(std::make_unique<MockDevice>(), config, std::make_unique<MockLogger>());

    uint8_t buffer[sizeof(NetworkPadReport)];
    memcpy(buffer, packet, sizeof(packet));

    EXPECT_EQ(controller.ParseData(buffer, sizeof(buffer), &rawData, &input_idx), Status::Success);

    EXPECT_TRUE(controller.IsControllerConnected(0));
    EXPECT_TRUE(rawData.buttons[static_cast<uint8_t>(GamepadButton::A)]);
    EXPECT_FALSE(rawData.buttons[static_cast<uint8_t>(GamepadButton::B)]);
    EXPECT_FLOAT_EQ(rawData.analog[AnalogAxis::X], 0.0f);
    EXPECT_FLOAT_EQ(rawData.analog[AnalogAxis::Y], -1.0f);
    EXPECT_FLOAT_EQ(rawData.motion.accel[1], 1.0f);
    EXPECT_FLOAT_EQ(rawData.motion.gyro[2], 2.0f);
}
