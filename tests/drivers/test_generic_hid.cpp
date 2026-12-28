#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include "controllerlib/drivers/GenericHIDController.h"
#include "Config.h"
#include "mocks/Device.h"
#include "mocks/Logger.h"
#include "mocks/USBEndpoint.h"
#include "mocks/USBInterface.h"

#include <cstring>
#include <vector>

using namespace controllerlib;
using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
    MATCHER_P(ReportIs, expected, "")
    {
        return std::memcmp(arg, expected.data(), expected.size()) == 0;
    }

    // Gamepad with 8 buttons, X/Y and a 4-byte output report, the layout of a Betop BFM pad.
    const uint8_t Descriptor[]{
        0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,
        0x05, 0x09, 0x19, 0x01, 0x29, 0x08, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
        0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x02, 0x81, 0x02,
        0x06, 0x00, 0xFF, 0x09, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04, 0x91, 0x02,
        0xC0};

    IUSBInterface::InterfaceDescriptor InterfaceDescriptor{.bInterfaceNumber = 2};

    // A pad with an IN endpoint only, so output reports can only go through the control pipe.
    std::unique_ptr<GenericHIDController> MakePad(const ControllerConfig &config, NiceMock<MockUSBInterface> **interfaceOut)
    {
        auto in = std::make_unique<NiceMock<MockUSBEndpoint>>(IUSBEndpoint::Direction::In);
        ON_CALL(*in, Open(_)).WillByDefault(Return(Status::Success));

        auto interface = std::make_unique<NiceMock<MockUSBInterface>>(std::move(in), nullptr);
        ON_CALL(*interface, Open()).WillByDefault(Return(Status::Success));
        ON_CALL(*interface, GetDescriptor()).WillByDefault(Return(&InterfaceDescriptor));
        ON_CALL(*interface, ControlTransferInput(_, _, _, _, _, _)).WillByDefault([](uint8_t, uint8_t, uint16_t, uint16_t, void *buffer, uint16_t *wLength) {
            std::memcpy(buffer, Descriptor, sizeof(Descriptor));
            *wLength = sizeof(Descriptor);
            return Status::Success;
        });
        ON_CALL(*interface, ControlTransferOutput(_, _, _, _, _, _)).WillByDefault(Return(Status::Success));
        EXPECT_CALL(*interface, ControlTransferOutput(_, _, _, _, _, _)).Times(::testing::AnyNumber());
        *interfaceOut = interface.get();

        return std::make_unique<GenericHIDController>(std::make_unique<MockDevice>(0x20bc, 0x5500, std::move(interface)), config, std::make_unique<MockLogger>());
    }
} // namespace

// No interrupt OUT endpoint: the vibration= report goes as SET_REPORT, first with the motors off (#140).
TEST(GenericHid, test_pad_without_output_endpoint_rumbles_through_set_report)
{
    ControllerConfig config;
    ASSERT_TRUE(syscon::ParseRumbleTemplate("00 00 LL RR", &config.rumble));
    NiceMock<MockUSBInterface> *interface = nullptr;
    auto pad = MakePad(config, &interface);

    const std::vector<uint8_t> off{0x00, 0x00, 0x00, 0x00};
    const std::vector<uint8_t> on{0x00, 0x00, 0xFF, 0x7F};
    {
        ::testing::InSequence order;
        EXPECT_CALL(*interface, ControlTransferOutput(0x21, 0x09, 0x0200, 2, ReportIs(off), 4));
        EXPECT_CALL(*interface, ControlTransferOutput(0x21, 0x09, 0x0200, 2, ReportIs(on), 4));
    }

    ASSERT_EQ(pad->Initialize(), Status::Success);
    EXPECT_EQ(pad->SetRumble(0, RumbleValue{.left = {.amp_low = 1.0f, .amp_high = 0.5f}}), Status::Success);
}

TEST(GenericHid, test_pad_without_template_sends_no_output_report)
{
    NiceMock<MockUSBInterface> *interface = nullptr;
    auto pad = MakePad(ControllerConfig{}, &interface);

    EXPECT_CALL(*interface, ControlTransferOutput(_, 0x09, _, _, _, _)).Times(0);

    ASSERT_EQ(pad->Initialize(), Status::Success);
    EXPECT_FALSE(pad->Support(ControllerFeature::Rumble));
}
