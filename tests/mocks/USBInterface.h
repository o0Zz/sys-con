#pragma once
#include "controllerlib/IUSBInterface.h"
#include <gmock/gmock.h>

class MockUSBInterface : public controllerlib::IUSBInterface
{
public:
    MockUSBInterface(std::unique_ptr<controllerlib::IUSBEndpoint> &&input, std::unique_ptr<controllerlib::IUSBEndpoint> &&output) : IUSBInterface()
    {
        m_in_endpoint = std::move(input);
        m_out_endpoint = std::move(output);
    }
    ~MockUSBInterface() override {}

    MOCK_METHOD(controllerlib::Status, Open, (), (override));
    MOCK_METHOD(void, Close, (), (override));
    MOCK_METHOD(controllerlib::Status, ControlTransferInput, (uint8_t bmRequestType, uint8_t bmRequest, uint16_t wValue, uint16_t wIndex, void *buffer, uint16_t *wLength), (override));
    MOCK_METHOD(controllerlib::Status, ControlTransferOutput, (uint8_t bmRequestType, uint8_t bmRequest, uint16_t wValue, uint16_t wIndex, const void *buffer, uint16_t wLength), (override));

    controllerlib::IUSBEndpoint *GetEndpoint(controllerlib::IUSBEndpoint::Direction direction, uint8_t index) override
    {
        if (direction == controllerlib::IUSBEndpoint::Direction::In && index == 0)
        {
            return m_in_endpoint.get();
        }
        else if (direction == controllerlib::IUSBEndpoint::Direction::Out && index == 0)
        {
            return m_out_endpoint.get();
        }
        return nullptr;
    }
    MOCK_METHOD(InterfaceDescriptor *, GetDescriptor, (), (override));

private:
    std::unique_ptr<controllerlib::IUSBEndpoint> m_in_endpoint;
    std::unique_ptr<controllerlib::IUSBEndpoint> m_out_endpoint;
};
