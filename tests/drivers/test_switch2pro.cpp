#include <gtest/gtest.h>
#include "controllerlib/drivers/Switch2ProController.h"
#include "Config.h"
#include "StdFileManager.h"
#include "mocks/Logger.h"
#include <cmath>
#include <cstring>
#include <array>
#include <chrono>
#include <deque>
#include <thread>
#include <vector>

using namespace controllerlib;

// The replies and reports below were captured from a real controller.
namespace
{
    using Bytes = std::vector<uint8_t>;

    const Bytes LeftStick{0xDA, 0x67, 0x83, 0x5E, 0xE6, 0x5D, 0x3D, 0x76, 0x60};
    const Bytes RestingReport{0x09, 0x00, 0x1F, 0x00, 0x00, 0x00, 0xF1, 0x07, 0x86, 0x52, 0xD8, 0x82, 0x38, 0x00, 0x00, 0x1E};

    struct FakeController
    {
        std::deque<Bytes> replies;
        std::deque<Bytes> reports;
        std::vector<Bytes> commands;
        std::vector<Bytes> rumble;
        bool rumble_busy = false;
        bool answers = true;
        int lost_replies = 0;
        bool blank_flash = false;
        std::vector<std::pair<uint32_t, Bytes>> user_calibration;

        void Receive(const Bytes &command)
        {
            commands.push_back(command);
            if (!answers || lost_replies-- > 0)
                return;

            Bytes reply{command[0], 0x01, 0x00, command[3], 0x00, 0xF8, 0x00, 0x00};
            if (command[0] == 0x02)
            {
                reply.resize(0x50, 0xFF);
                reply[8] = 0x40;
                std::memcpy(&reply[12], &command[12], 4);
                if (!blank_flash)
                    std::memcpy(&reply[0x10 + 0x28], LeftStick.data(), LeftStick.size());
                const uint32_t address = command[12] | (command[13] << 8) | (command[14] << 16) | (command[15] << 24);
                for (const auto &[user_address, stick] : user_calibration)
                {
                    if (user_address != address)
                        continue;
                    std::fill(reply.begin() + 0x10, reply.end(), 0xFF);
                    reply[0x10] = 0xB2;
                    reply[0x11] = 0xA1;
                    std::memcpy(&reply[0x12], stick.data(), stick.size());
                }
            }
            for (size_t at = 0; at < reply.size(); at += 64)
                replies.emplace_back(reply.begin() + at, reply.begin() + std::min(at + 64, reply.size()));
        }

        std::vector<Bytes> CommandsOf(uint8_t id, uint8_t sub) const
        {
            std::vector<Bytes> found;
            for (const Bytes &command : commands)
                if (command[0] == id && command[3] == sub)
                    found.push_back(command);
            return found;
        }
    };

    class FakeEndpoint : public IUSBEndpoint
    {
    public:
        FakeEndpoint(FakeController &pad, Direction direction, bool hid) : m_pad(pad), m_direction(direction), m_hid(hid) { m_descriptor.wMaxPacketSize = 64; }
        Status Open(int) override { return Status::Success; }
        void Close() override {}
        Status Write(const uint8_t *data, size_t size) override
        {
            EXPECT_FALSE(m_hid) << "output reports must not hold up the input";
            m_pad.Receive(Bytes(data, data + size));
            return Status::Success;
        }
        Status WriteNoWait(const uint8_t *data, size_t size) override
        {
            EXPECT_TRUE(m_hid);
            if (m_pad.rumble_busy)
                return Status::Timeout;
            m_pad.rumble.emplace_back(data, data + size);
            return Status::Success;
        }
        Status Read(uint8_t *out, size_t *size, uint64_t) override
        {
            std::deque<Bytes> &queue = m_hid ? m_pad.reports : m_pad.replies;
            if (queue.empty())
                return Status::Timeout;
            *size = std::min(*size, queue.front().size());
            std::memcpy(out, queue.front().data(), *size);
            queue.pop_front();
            return Status::Success;
        }
        Direction GetDirection() override { return m_direction; }
        EndpointDescriptor *GetDescriptor() override { return &m_descriptor; }

    private:
        FakeController &m_pad;
        Direction m_direction;
        bool m_hid;
        EndpointDescriptor m_descriptor{};
    };

    class FakeInterface : public IUSBInterface
    {
    public:
        FakeInterface(FakeController &pad, uint8_t interface_class, int *opened)
            : m_in(pad, IUSBEndpoint::Direction::In, interface_class == 3), m_out(pad, IUSBEndpoint::Direction::Out, interface_class == 3), m_opened(opened)
        {
            m_descriptor.bInterfaceClass = interface_class;
        }
        Status Open() override
        {
            (*m_opened)++;
            EXPECT_NE(m_descriptor.bInterfaceClass, 0x01) << "the audio interfaces belong to the console";
            return Status::Success;
        }
        void Close() override {}
        Status ControlTransferInput(uint8_t, uint8_t, uint16_t, uint16_t, void *, uint16_t *) override { return Status::NotImplemented; }
        Status ControlTransferOutput(uint8_t, uint8_t, uint16_t, uint16_t, const void *, uint16_t) override { return Status::NotImplemented; }
        IUSBEndpoint *GetEndpoint(IUSBEndpoint::Direction direction, uint8_t index) override
        {
            // As on the console: endpoint 1 is in the first slot, the command endpoints (2) in the second.
            if (index != (m_descriptor.bInterfaceClass == 0x03 ? 0 : 1))
                return nullptr;
            return direction == IUSBEndpoint::Direction::In ? &m_in : &m_out;
        }
        InterfaceDescriptor *GetDescriptor() override { return &m_descriptor; }

    private:
        FakeEndpoint m_in;
        FakeEndpoint m_out;
        int *m_opened;
        InterfaceDescriptor m_descriptor{};
    };

    class FakeDevice : public IUSBDevice
    {
    public:
        FakeDevice(FakeController &pad, const std::vector<uint8_t> &classes, int *opened)
        {
            m_vendor_id = Switch2ProController::VendorId;
            m_product_id = Switch2ProController::ProductId;
            for (uint8_t interface_class : classes)
                m_interfaces.push_back(std::make_unique<FakeInterface>(pad, interface_class, opened));
        }
        Status Open() override { return Status::Success; }
        void Close() override {}
    };

    class Switch2Pro : public testing::Test
    {
    protected:
        std::unique_ptr<Switch2ProController> Make(const std::vector<uint8_t> &classes = {0x03, 0xFF})
        {
            syscon::StdFileManager files;
            settings = *syscon::ConfigFile(files, CONFIG_FULLPATH_PROJECT).LoadController(Switch2ProController::VendorId, Switch2ProController::ProductId, false, "");
            return std::make_unique<Switch2ProController>(std::make_unique<FakeDevice>(pad, classes, &opened), settings.controller, std::make_unique<MockLogger>());
        }

        NormalizedButtonData Play(Switch2ProController &controller, Bytes report)
        {
            report.resize(64);
            pad.reports.push_back(report);
            NormalizedButtonData data{};
            uint16_t input_idx = 0;
            EXPECT_EQ(controller.ReadInput(&data, &input_idx, 1000), Status::Success);
            EXPECT_EQ(input_idx, 0);
            return data;
        }

        FakeController pad;
        syscon::ControllerSettings settings;
        int opened = 0;
    };
} // namespace

TEST_F(Switch2Pro, test_shipped_config_selects_the_driver)
{
    Make();
    EXPECT_EQ(settings.driver, "switch2pro");
    EXPECT_EQ(settings.style.type, syscon::ControllerType::ProWithBattery);
}

TEST_F(Switch2Pro, test_start_reads_calibration_and_starts_reports)
{
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);

    EXPECT_EQ(opened, 2);
    EXPECT_EQ(controller->GetLeftCalibration().x.neutral, 2010);
    EXPECT_EQ(controller->GetLeftCalibration().y.neutral, 2102);
    EXPECT_EQ(pad.CommandsOf(0x03, 0x0A).size(), 1u);
    EXPECT_EQ(pad.CommandsOf(0x03, 0x0D).size(), 1u);
    ASSERT_EQ(pad.CommandsOf(0x09, 0x07).size(), 1u);
    EXPECT_EQ(pad.CommandsOf(0x09, 0x07)[0][8], 0x01);
}

TEST_F(Switch2Pro, test_never_sends_a_pairing_command)
{
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);
    for (const Bytes &command : pad.commands)
    {
        EXPECT_NE(command[0], 0x15);
        EXPECT_FALSE(command[0] == 0x03 && command[3] >= 0x07 && command[3] <= 0x09);
    }
}

TEST_F(Switch2Pro, test_lost_and_stale_replies_are_survived)
{
    pad.lost_replies = 1;
    pad.replies.push_back({0x09, 0x01, 0x00, 0x07, 0x00, 0xF8, 0x00, 0x00});
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);
    EXPECT_EQ(controller->GetLeftCalibration().x.neutral, 2010);
}

TEST_F(Switch2Pro, test_user_calibration_wins_over_the_factory_one)
{
    // Neutral 2000/2100, travel 1500 each way, packed as the controller packs it.
    pad.user_calibration.push_back({0x1FC040, {0xD0, 0x47, 0x83, 0xDC, 0xC5, 0x5D, 0xDC, 0xC5, 0x5D}});
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);
    EXPECT_EQ(controller->GetLeftCalibration().x.neutral, 2000);
    EXPECT_EQ(controller->GetLeftCalibration().y.neutral, 2100);
    EXPECT_EQ(controller->GetLeftCalibration().x.max, 1500);
}

TEST_F(Switch2Pro, test_blank_calibration_falls_back_to_nominal)
{
    pad.blank_flash = true;
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);
    EXPECT_EQ(controller->GetLeftCalibration().x.neutral, 2048);
}

TEST_F(Switch2Pro, test_silent_controller_fails_to_start)
{
    pad.answers = false;
    EXPECT_NE(Make()->Initialize(), Status::Success);
    EXPECT_LE(pad.commands.size(), 9u);
}

TEST_F(Switch2Pro, test_missing_interface_fails_to_start)
{
    EXPECT_EQ(Make({0xFF})->Initialize(), Status::NoInterfaces);
    EXPECT_EQ(Make({0x03})->Initialize(), Status::NoInterfaces);
}

TEST_F(Switch2Pro, test_resting_sticks_read_exactly_zero)
{
    // The d-pad is dead in some games as long as a stick is not at 0,0.
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);
    const NormalizedButtonData data = Play(*controller, RestingReport);
    for (const NormalizedStick &stick : data.sticks)
    {
        EXPECT_EQ(stick.axis_x, 0.0f);
        EXPECT_EQ(stick.axis_y, 0.0f);
    }
    for (GamepadButton button : AllDigitalButtons)
        EXPECT_FALSE(data.buttons[button]);
}

TEST_F(Switch2Pro, test_stick_directions)
{
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);

    Bytes report = RestingReport;
    report[6] = 0xFF; // x = 0xFFF, y = 0xFFF: right and up
    report[7] = 0xFF;
    report[8] = 0xFF;
    NormalizedButtonData data = Play(*controller, report);
    EXPECT_FLOAT_EQ(data.sticks[0].axis_x, 1.0f);
    EXPECT_FLOAT_EQ(data.sticks[0].axis_y, -1.0f); // The library counts down as positive

    report = RestingReport;
    report[9] = report[10] = report[11] = 0x00;
    data = Play(*controller, report);
    EXPECT_FLOAT_EQ(data.sticks[1].axis_x, -1.0f);
    EXPECT_FLOAT_EQ(data.sticks[1].axis_y, 1.0f);
}

TEST_F(Switch2Pro, test_every_button_through_the_shipped_config)
{
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);

    constexpr struct
    {
        uint8_t offset;
        uint8_t mask;
        GamepadButton button;
    } Expected[] = {
        {3, 0x01, GamepadButton::B}, {3, 0x02, GamepadButton::A}, {3, 0x04, GamepadButton::Y}, {3, 0x08, GamepadButton::X},
        {3, 0x10, GamepadButton::R}, {3, 0x20, GamepadButton::ZR}, {3, 0x40, GamepadButton::Plus}, {3, 0x80, GamepadButton::RightStickClick},
        {4, 0x01, GamepadButton::DpadDown}, {4, 0x02, GamepadButton::DpadRight}, {4, 0x04, GamepadButton::DpadLeft}, {4, 0x08, GamepadButton::DpadUp},
        {4, 0x10, GamepadButton::L}, {4, 0x20, GamepadButton::ZL}, {4, 0x40, GamepadButton::Minus}, {4, 0x80, GamepadButton::LeftStickClick},
        {5, 0x01, GamepadButton::Home}, {5, 0x02, GamepadButton::Capture},
    };

    for (const auto &expected : Expected)
    {
        Bytes report = RestingReport;
        report[expected.offset] |= expected.mask;
        const NormalizedButtonData data = Play(*controller, report);
        for (GamepadButton button : AllDigitalButtons)
            EXPECT_EQ(data.buttons[button], button == expected.button) << "byte " << int(expected.offset) << " mask " << int(expected.mask);
    }

    // The controller has real HOME and Capture buttons, so the combinations must stay ordinary.
    Bytes report = RestingReport;
    report[4] |= 0x40 | 0x01;
    const NormalizedButtonData data = Play(*controller, report);
    EXPECT_TRUE(data.buttons[GamepadButton::Minus]);
    EXPECT_TRUE(data.buttons[GamepadButton::DpadDown]);
    EXPECT_FALSE(data.buttons[GamepadButton::Home]);
}

TEST_F(Switch2Pro, test_other_reports_are_ignored)
{
    auto controller = Make();
    RawInputData raw;
    uint16_t input_idx = 0;
    uint8_t other[64]{0x05};
    uint8_t cut[8]{0x09};
    EXPECT_EQ(controller->ParseData(other, sizeof(other), &raw, &input_idx), Status::NothingTodo);
    EXPECT_EQ(controller->ParseData(cut, sizeof(cut), &raw, &input_idx), Status::UnexpectedData);
}

TEST_F(Switch2Pro, test_player_led_does_not_need_a_reply)
{
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);
    pad.answers = false;
    pad.commands.clear();

    EXPECT_EQ(controller->SetPlayerLed(0, 1), Status::Success);
    ASSERT_EQ(pad.commands.size(), 1u);
    EXPECT_EQ(pad.commands[0][8], 0x03);
    EXPECT_EQ(controller->SetPlayerLed(0, 8), Status::InvalidIndex);
}

namespace
{
    // A report with the given orientation, packed the way the controller packs it.
    Bytes MotionReport(uint16_t sample, const double (&q)[4])
    {
        Bytes report = RestingReport;
        report.resize(64);
        uint8_t *motion = &report[16];
        motion[0] = sample & 0xFF;
        motion[1] = ((sample >> 8) & 0x0F) | 0x30;

        int largest = 0;
        for (int i = 1; i < 4; i++)
            if (std::abs(q[i]) > std::abs(q[largest]))
                largest = i;

        uint32_t packed[3];
        for (int i = 0; i < 3; i++)
            packed[i] = static_cast<uint32_t>(std::lround((q[(largest + 1 + i) % 4] / q[largest] + 1.0) / 2.0 * 0x1FFFFFF));

        motion[4] = static_cast<uint8_t>((largest + 3) % 4);
        motion[5] = static_cast<uint8_t>(packed[0] << 1);
        motion[6] = static_cast<uint8_t>(packed[0] >> 7);
        motion[7] = static_cast<uint8_t>(packed[0] >> 15);
        motion[8] = static_cast<uint8_t>((packed[0] >> 23) & 0x03);
        motion[9] = static_cast<uint8_t>(packed[1]);
        motion[10] = static_cast<uint8_t>(packed[1] >> 8);
        motion[11] = static_cast<uint8_t>(packed[1] >> 16);
        motion[12] = static_cast<uint8_t>(((packed[1] >> 24) & 0x01) | (packed[2] << 7));
        motion[13] = static_cast<uint8_t>(packed[2] >> 1);
        motion[14] = static_cast<uint8_t>(packed[2] >> 9);
        motion[15] = static_cast<uint8_t>(packed[2] >> 17);
        return report;
    }

    void WaitRumblePeriod() { std::this_thread::sleep_for(std::chrono::milliseconds(13)); }
} // namespace

TEST_F(Switch2Pro, test_acceleration_of_a_captured_report)
{
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);
    EXPECT_TRUE(controller->Support(ControllerFeature::Motion));

    // Held tilted and still: 1 g in all, most of it upwards (+Y).
    const Bytes captured{0x09, 0x00, 0x1F, 0x00, 0x00, 0x00, 0xF1, 0x07, 0x86, 0x52, 0xD8, 0x82, 0x38, 0x00, 0x00, 0x1E,
                         0x04, 0x50, 0x00, 0x0C, 0x00, 0xE0, 0x00, 0x00, 0x02, 0xEA, 0xFF, 0xFF, 0x00, 0xD9, 0xFF, 0x7F,
                         0xE0, 0x31, 0x04, 0x09, 0x38, 0x91, 0x6E, 0xFD, 0x30, 0xCC, 0x42, 0x0D, 0x80, 0x01, 0x00, 0x00};
    const NormalizedMotion motion = Play(*controller, captured).motion;
    EXPECT_NEAR(motion.accel[0], 0.564 * StandardGravity, 0.01);
    EXPECT_NEAR(motion.accel[1], 0.829 * StandardGravity, 0.01);
    EXPECT_NEAR(motion.accel[2], 0.161 * StandardGravity, 0.01);
    for (float rate : motion.gyro)
        EXPECT_EQ(rate, 0.0f) << "the first report has nothing to compare with";
}

TEST_F(Switch2Pro, test_rotation_rate_from_the_change_in_orientation)
{
    // Component of the turn that each of the library's axes (right, up, towards the player) reads, and its sign.
    constexpr struct { int component; double sign; } Axes[] = {{3, 1.0}, {1, -1.0}, {2, 1.0}};
    constexpr double Rate = 3.0; // rad/s
    constexpr int Step = 3;      // Samples of 1.25 ms between two reports

    for (int axis = 0; axis < 3; axis++)
    {
        auto controller = Make();
        ASSERT_EQ(controller->Initialize(), Status::Success);

        // Through a full turn, so every component is the largest at some point and the counter wraps.
        uint16_t sample = 3900;
        for (int i = 0; i < 600; i++, sample = (sample + Step) & 0xFFF)
        {
            const double half = Rate * Step * 0.00125 * i / 2.0;
            double q[4] = {std::cos(half), 0.0, 0.0, 0.0};
            q[Axes[axis].component] = Axes[axis].sign * std::sin(half);
            const NormalizedMotion motion = Play(*controller, MotionReport(sample, q)).motion;
            if (i == 0)
                continue;
            for (int other = 0; other < 3; other++)
                ASSERT_NEAR(motion.gyro[other], other == axis ? Rate : 0.0, 0.01) << "axis " << axis << " report " << i;
        }
    }
}

TEST_F(Switch2Pro, test_repeated_missing_and_late_motion_samples)
{
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);
    const auto turned = [](double angle) { return std::array<double, 2>{std::cos(angle / 2), std::sin(angle / 2)}; };
    const auto play = [&](uint16_t sample, double angle) {
        const auto [w, z] = turned(angle);
        const double q[4] = {w, 0.0, 0.0, z};
        return Play(*controller, MotionReport(sample, q)).motion.gyro[0];
    };

    play(100, 0.0);
    EXPECT_NEAR(play(104, 0.01), 2.0, 0.01);
    EXPECT_NEAR(play(104, 0.01), 2.0, 0.01) << "the same sample again is not a standstill";
    EXPECT_NEAR(play(112, 0.03), 2.0, 0.01) << "a lost report: twice the turn in twice the time";
    EXPECT_EQ(play(1112, 1.0), 0.0f) << "after a pause";

    Bytes without = RestingReport;
    without[15] = 0;
    EXPECT_EQ(Play(*controller, without).motion.gyro[0], 0.0f);
}

TEST_F(Switch2Pro, test_rumble_is_repeated_limited_and_stopped)
{
    auto controller = Make();
    ASSERT_EQ(controller->Initialize(), Status::Success);
    EXPECT_TRUE(controller->Support(ControllerFeature::Rumble));

    for (int i = 0; i < 5; i++)
        Play(*controller, RestingReport);
    EXPECT_TRUE(pad.rumble.empty()) << "nothing is sent without rumble";

    RumbleValue rumble;
    rumble.left.amp_low = 5.0f; // More than full scale
    rumble.left.amp_high = 1.0f;
    ASSERT_EQ(controller->SetRumble(0, rumble), Status::Success);
    for (int i = 0; i < 50; i++)
        Play(*controller, RestingReport);
    ASSERT_LE(pad.rumble.size(), 3u) << "not with every input report";
    WaitRumblePeriod();
    Play(*controller, RestingReport);
    ASSERT_GE(pad.rumble.size(), 2u);

    const Bytes report = pad.rumble.back();
    ASSERT_EQ(report.size(), 64u);
    EXPECT_EQ(report[0], 0x02);
    EXPECT_EQ(report[0x01] & 0xF0, 0x50);
    EXPECT_EQ(report[0x01], report[0x11]);
    EXPECT_NE(report[0x01], pad.rumble.front()[0x01]);

    const auto high = [&](int at) { return ((report[at + 2] & 0xFC) << 4) | ((report[at + 3] & 0x0F) << 12); };
    const auto low = [&](int at) { return (report[at + 4] & 0xC0) | (report[at + 5] << 8); };
    EXPECT_LE(high(0x01), 29000);
    EXPECT_LE(low(0x01), 29000);
    EXPECT_GT(high(0x01), 28900);
    EXPECT_GT(low(0x01), 28900);
    EXPECT_EQ(high(0x11), 0) << "the right side was not asked to rumble";
    EXPECT_EQ(low(0x11), 0);

    // The stop must get through, also when the previous report is still on its way.
    ASSERT_EQ(controller->SetRumble(0, RumbleValue{}), Status::Success);
    pad.rumble_busy = true;
    WaitRumblePeriod();
    Play(*controller, RestingReport);
    pad.rumble_busy = false;
    pad.rumble.clear();
    Play(*controller, RestingReport);
    ASSERT_EQ(pad.rumble.size(), 1u);
    const Bytes stop = pad.rumble[0];
    for (int at : {0x01, 0x11})
    {
        EXPECT_EQ((stop[at + 2] & 0xFC) | (stop[at + 3] & 0x0F), 0);
        EXPECT_EQ((stop[at + 4] & 0xC0) | stop[at + 5], 0);
    }
    WaitRumblePeriod();
    Play(*controller, RestingReport);
    EXPECT_EQ(pad.rumble.size(), 1u) << "and is said once";
}
