#pragma once
#include "SwitchUSBEndpoint.h"
#include "IUSBInterface.h"
#include <memory>

namespace syscon
{
    class SwitchUSBInterface : public controllerlib::IUSBInterface
    {
    public:
        static constexpr size_t MaxEndpoints = 15;

    private:
        UsbHsClientIfSession m_session;
        UsbHsInterface m_interface;
        std::unique_ptr<controllerlib::IUSBEndpoint> m_in_endpoints[MaxEndpoints];
        std::unique_ptr<controllerlib::IUSBEndpoint> m_out_endpoints[MaxEndpoints];

    public:
        SwitchUSBInterface(UsbHsInterface &interface);
        ~SwitchUSBInterface();

        virtual controllerlib::Status Open() override;
        virtual void Close() override;

        virtual controllerlib::Status ControlTransferInput(u8 bmRequestType, u8 bmRequest, u16 wValue, u16 wIndex, void *buffer, u16 *wLength) override;
        virtual controllerlib::Status ControlTransferOutput(u8 bmRequestType, u8 bmRequest, u16 wValue, u16 wIndex, const void *buffer, u16 wLength) override;

        // A Switch interface has 15 endpoints per direction.
        virtual controllerlib::IUSBEndpoint *GetEndpoint(controllerlib::IUSBEndpoint::Direction direction, uint8_t index) override;

        inline s32 GetID() { return m_session.ID; }
        virtual controllerlib::IUSBInterface::InterfaceDescriptor *GetDescriptor() override { return reinterpret_cast<controllerlib::IUSBInterface::InterfaceDescriptor *>(&m_interface.inf.interface_desc); }
    };
} // namespace syscon
