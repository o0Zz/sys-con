#include <gtest/gtest.h>

#include "controllerlib/drivers/Xbox360WirelessController.h"
#include "mocks/Logger.h"
#include "mocks/USBEndpoint.h"
#include "mocks/USBInterface.h"

using namespace controllerlib;
using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

namespace
{
    class ReceiverDevice : public IUSBDevice
    {
    public:
        explicit ReceiverDevice(int slots)
        {
            m_vendor_id = 0x045e;
            m_product_id = 0x0719;

            for (int i = 0; i < slots; i++)
            {
                auto in = std::make_unique<NiceMock<MockUSBEndpoint>>(IUSBEndpoint::Direction::In);
                auto out = std::make_unique<NiceMock<MockUSBEndpoint>>(IUSBEndpoint::Direction::Out);
                ON_CALL(*in, Open(_)).WillByDefault(Return(Status::Success));
                ON_CALL(*out, Open(_)).WillByDefault(Return(Status::Success));
                ON_CALL(*out, Write(_, _)).WillByDefault(Return(Status::Success));
                outEndpoints.push_back(out.get());

                auto interface = std::make_unique<NiceMock<MockUSBInterface>>(std::move(in), std::move(out));
                ON_CALL(*interface, Open()).WillByDefault(Return(Status::Success));
                m_interfaces.push_back(std::move(interface));
            }
        }

        Status Open() override { return Status::Success; }
        void Close() override {}

        std::vector<NiceMock<MockUSBEndpoint> *> outEndpoints;
    };

    // 29-byte reports as read from receivers; button1 (A) held in the pad data.
    constexpr uint8_t PadDataButton1[29] = {0x00, 0x01, 0x00, 0xF0, 0x00, 0x13, 0x00, 0x10, 0xFF, 0xEA, 0x48, 0x0A, 0xD0, 0x18, 0x00, 0x07, 0x43, 0xEC};

    std::vector<uint8_t> WithHeader(const uint8_t (&report)[29], uint8_t byte2, uint8_t byte3)
    {
        std::vector<uint8_t> packet(std::begin(report), std::end(report));
        packet[2] = byte2;
        packet[3] = byte3;
        return packet;
    }
} // namespace

// Generic 045e-0719 receivers expose fewer slots than Microsoft's four (#139).
TEST(Xbox360Wireless, test_two_slot_receiver_initializes)
{
    auto device = std::make_unique<ReceiverDevice>(2);
    for (auto *out : device->outEndpoints)
        EXPECT_CALL(*out, Write(_, _)).Times(::testing::AtLeast(1));

    Xbox360WirelessController controller(std::move(device), ControllerConfig{}, std::make_unique<MockLogger>());

    EXPECT_EQ(controller.Initialize(), Status::Success);
}

TEST(Xbox360Wireless, test_two_slot_receiver_connects_second_slot)
{
    Xbox360WirelessController controller(std::make_unique<ReceiverDevice>(2), ControllerConfig{}, std::make_unique<MockLogger>());
    ASSERT_EQ(controller.Initialize(), Status::Success);

    RawInputData rawData;
    uint16_t input_idx = 1;
    uint8_t connected[2] = {0x08, 0x80};

    EXPECT_EQ(controller.ParseData(connected, sizeof(connected), &rawData, &input_idx), Status::NothingTodo);
    EXPECT_FALSE(controller.IsControllerConnected(0));
    EXPECT_TRUE(controller.IsControllerConnected(1));
    EXPECT_FALSE(controller.IsControllerConnected(2));
    EXPECT_FALSE(controller.IsControllerConnected(3));
}

// Microsoft receiver: 08 80 links the pad, pad data follows, 08 00 unlinks it.
TEST(Xbox360Wireless, test_microsoft_receiver_link_data_unlink)
{
    auto device = std::make_unique<ReceiverDevice>(4);
    auto *slot2 = device->outEndpoints[2];
    Xbox360WirelessController controller(std::move(device), ControllerConfig{}, std::make_unique<MockLogger>());
    ASSERT_EQ(controller.Initialize(), Status::Success);
    ::testing::Mock::VerifyAndClearExpectations(slot2);

    RawInputData rawData;
    uint16_t input_idx = 2;
    uint8_t linked[2] = {0x08, 0x80};
    uint8_t unlinked[2] = {0x08, 0x00};
    auto data = WithHeader(PadDataButton1, 0x00, 0xF0);

    EXPECT_CALL(*slot2, Write(_, _)).Times(3).WillRepeatedly(Return(Status::Success));
    EXPECT_EQ(controller.ParseData(linked, sizeof(linked), &rawData, &input_idx), Status::NothingTodo);
    EXPECT_TRUE(controller.IsControllerConnected(2));
    ::testing::Mock::VerifyAndClearExpectations(slot2);

    EXPECT_CALL(*slot2, Write(_, _)).Times(0);
    EXPECT_EQ(controller.ParseData(data.data(), data.size(), &rawData, &input_idx), Status::Success);
    EXPECT_TRUE(rawData.buttons[1]);
    ::testing::Mock::VerifyAndClearExpectations(slot2);

    EXPECT_CALL(*slot2, Write(_, _)).Times(1).WillRepeatedly(Return(Status::Success));
    EXPECT_EQ(controller.ParseData(unlinked, sizeof(unlinked), &rawData, &input_idx), Status::NothingTodo);
    EXPECT_FALSE(controller.IsControllerConnected(2));
}

// Generic 045e-0719 receivers never send 08 80: the first pad data links the slot (#139).
TEST(Xbox360Wireless, test_generic_receiver_pad_data_connects_slot)
{
    auto device = std::make_unique<ReceiverDevice>(2);
    auto *slot0 = device->outEndpoints[0];
    Xbox360WirelessController controller(std::move(device), ControllerConfig{}, std::make_unique<MockLogger>());
    ASSERT_EQ(controller.Initialize(), Status::Success);
    ::testing::Mock::VerifyAndClearExpectations(slot0);

    RawInputData rawData;
    uint16_t input_idx = 0;
    auto data = WithHeader(PadDataButton1, 0x00, 0xF0);

    EXPECT_CALL(*slot0, Write(_, _)).Times(3).WillRepeatedly(Return(Status::Success));
    EXPECT_EQ(controller.ParseData(data.data(), data.size(), &rawData, &input_idx), Status::Success);
    EXPECT_TRUE(controller.IsControllerConnected(0));
    EXPECT_FALSE(controller.IsControllerConnected(1));
    EXPECT_TRUE(rawData.buttons[1]);
    ::testing::Mock::VerifyAndClearExpectations(slot0);

    EXPECT_CALL(*slot0, Write(_, _)).Times(0);
    EXPECT_EQ(controller.ParseData(data.data(), data.size(), &rawData, &input_idx), Status::Success);
}

// Generic receivers vary header bytes 2-3 on pad data; dropping those packets lost button releases (#139).
TEST(Xbox360Wireless, test_generic_receiver_header_variants_are_pad_data)
{
    const std::pair<uint8_t, uint8_t> headers[] = {{0x01, 0xF0}, {0x02, 0xF0}, {0x03, 0xF0}, {0x00, 0x60}};

    for (auto [byte2, byte3] : headers)
    {
        Xbox360WirelessController controller(std::make_unique<ReceiverDevice>(2), ControllerConfig{}, std::make_unique<MockLogger>());
        ASSERT_EQ(controller.Initialize(), Status::Success);

        RawInputData rawData;
        uint16_t input_idx = 0;
        auto data = WithHeader(PadDataButton1, byte2, byte3);

        EXPECT_EQ(controller.ParseData(data.data(), data.size(), &rawData, &input_idx), Status::Success) << std::hex << int(byte2) << " " << int(byte3);
        EXPECT_TRUE(rawData.buttons[1]);
    }
}

// Announce, idle and non-button reports from the generic receiver's log carry no pad state.
TEST(Xbox360Wireless, test_generic_receiver_non_input_reports_do_not_connect)
{
    Xbox360WirelessController controller(std::make_unique<ReceiverDevice>(2), ControllerConfig{}, std::make_unique<MockLogger>());
    ASSERT_EQ(controller.Initialize(), Status::Success);

    uint8_t announce[29] = {0x00, 0x0F, 0x00, 0xF0, 0x00, 0xAA, 0xE7, 0x9B, 0xFF, 0xB0, 0x54, 0x4D, 0x94, 0xA0};
    uint8_t idle[29] = {0x00, 0x00, 0x00, 0xF0};
    uint8_t notButtons[29] = {0x00, 0x01, 0x00, 0x13, 0xA2, 0x13, 0x00, 0x00, 0x1F, 0x00, 0x48, 0x0A, 0xD0, 0x18, 0x00, 0x07, 0x43, 0xEC};

    for (uint8_t *report : {announce, idle, notButtons})
    {
        RawInputData rawData;
        uint16_t input_idx = 0;
        EXPECT_EQ(controller.ParseData(report, 29, &rawData, &input_idx), Status::NothingTodo);
        EXPECT_FALSE(controller.IsControllerConnected(0));
    }
}

TEST(Xbox360Wireless, test_player_led_lights_the_players_quadrant)
{
    auto device = std::make_unique<ReceiverDevice>(2);
    auto *slot2 = device->outEndpoints[1];
    Xbox360WirelessController controller(std::move(device), ControllerConfig{}, std::make_unique<MockLogger>());
    ASSERT_EQ(controller.Initialize(), Status::Success);

    const uint8_t player3[12]{0x00, 0x02, 0x08, XBOX360LED_BOTTOMLEFT | 0x40};
    EXPECT_CALL(*slot2, Write(_, _)).Times(0);
    EXPECT_CALL(*slot2, Write(::testing::Truly([&](const uint8_t *data) { return std::equal(std::begin(player3), std::end(player3), data); }), sizeof(player3)))
        .WillOnce(Return(Status::Success));

    EXPECT_TRUE(controller.Support(ControllerFeature::PlayerLed));
    EXPECT_EQ(controller.SetPlayerLed(1, 2), Status::Success);
    EXPECT_EQ(controller.SetPlayerLed(1, Xbox360LedPlayers), Status::InvalidIndex);
}
