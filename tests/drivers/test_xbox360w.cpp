#include <gtest/gtest.h>

#include "drivers/Xbox360WirelessController.h"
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
            m_vendorID = 0x045e;
            m_productID = 0x0719;

            for (int i = 0; i < slots; i++)
            {
                auto in = std::make_unique<NiceMock<MockUSBEndpoint>>(IUSBEndpoint::USB_ENDPOINT_IN);
                auto out = std::make_unique<NiceMock<MockUSBEndpoint>>(IUSBEndpoint::USB_ENDPOINT_OUT);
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
