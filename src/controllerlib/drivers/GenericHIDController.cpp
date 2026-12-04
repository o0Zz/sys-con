#include "drivers/GenericHIDController.h"
#include "HIDReportDescriptor.h"
#include "HIDJoystick.h"
#include <string.h>

#define USB_DT_REPORT              0x22
#define USB_REQUEST_GET_DESCRIPTOR 0x06
#define USB_REQUEST_SET_REPORT     0x09
#define USB_REQUEST_SET_IDLE       0x0A

namespace controllerlib
{
    enum usb_request_recipient
    {
        USB_RECIPIENT_DEVICE = 0x00,
        USB_RECIPIENT_INTERFACE = 0x01,
        USB_RECIPIENT_ENDPOINT = 0x02,
        USB_RECIPIENT_OTHER = 0x03,
    };

    // https://www.usb.org/sites/default/files/documents/hid1_11.pdf  p55

    GenericHIDController::GenericHIDController(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, std::unique_ptr<ILogger> &&logger)
        : BaseController(std::move(device), config, std::move(logger)),
          m_joystick_count(0)
    {
        m_logger->Log(LogLevel::Debug, "GenericHIDController[%04x-%04x] Created !", m_device->GetVendor(), m_device->GetProduct());
    }

    GenericHIDController::~GenericHIDController()
    {
    }

    Status GenericHIDController::Initialize()
    {
        Status result = BaseController::Initialize();
        if (result != Status::Success)
            return result;

        uint8_t buffer[CONTROLLER_HID_REPORT_BUFFER_SIZE];
        uint16_t size = sizeof(buffer);

        result = m_interfaces[0]->ControlTransferOutput((uint8_t)IUSBEndpoint::USB_ENDPOINT_OUT | 0x20 | (uint8_t)USB_RECIPIENT_INTERFACE, USB_REQUEST_SET_IDLE, 0, m_interfaces[0]->GetDescriptor()->bInterfaceNumber, nullptr, 0);
        if (result != Status::Success)
            m_logger->Log(LogLevel::Error, "GenericHIDController[%04x-%04x] SET_IDLE failed, continue anyway ...", m_device->GetVendor(), m_device->GetProduct());

        result = m_interfaces[0]->ControlTransferInput((uint8_t)IUSBEndpoint::USB_ENDPOINT_IN | (uint8_t)USB_RECIPIENT_INTERFACE, USB_REQUEST_GET_DESCRIPTOR, (USB_DT_REPORT << 8), m_interfaces[0]->GetDescriptor()->bInterfaceNumber, buffer, &size);
        if (result != Status::Success)
        {
            m_logger->Log(LogLevel::Error, "GenericHIDController[%04x-%04x] Failed to get HID report descriptor", m_device->GetVendor(), m_device->GetProduct());
            return result;
        }

        m_logger->Log(LogLevel::Trace, "GenericHIDController[%04x-%04x] Got descriptor for interface %d", m_device->GetVendor(), m_device->GetProduct(), m_interfaces[0]->GetDescriptor()->bInterfaceNumber);
        m_logger->LogBuffer(LogLevel::Trace, buffer, size);

        m_logger->Log(LogLevel::Debug, "GenericHIDController[%04x-%04x] Parsing descriptor ...", m_device->GetVendor(), m_device->GetProduct());
        std::shared_ptr<HIDReportDescriptor> descriptor = std::make_shared<HIDReportDescriptor>(buffer, size);

        m_logger->Log(LogLevel::Debug, "GenericHIDController[%04x-%04x] Looking for joystick/gamepad profile ...", m_device->GetVendor(), m_device->GetProduct());
        m_joystick = std::make_shared<HIDJoystick>(descriptor);
        m_joystick_count = m_joystick->get_count();

        if (m_joystick_count == 0)
        {
            m_logger->Log(LogLevel::Error, "GenericHIDController[%04x-%04x] HID report descriptor don't contains joystick/gamepad", m_device->GetVendor(), m_device->GetProduct());
            return Status::HidIsNotJoystick;
        }

        // Wake up ShenZhen ShanWan / Betop BTP2185 V2 BFM (20bc:5500) per Linux hid-betopff.c
        if (m_device->GetVendor() == 0x20bc && m_device->GetProduct() == 0x5500)
        {
            uint8_t betop_init[4] = {0x00, 0x00, 0x00, 0x00};
            Status betop_res = m_interfaces[0]->ControlTransferOutput(
                (uint8_t)IUSBEndpoint::USB_ENDPOINT_OUT | 0x20 | (uint8_t)USB_RECIPIENT_INTERFACE,
                USB_REQUEST_SET_REPORT,
                0x0200,
                m_interfaces[0]->GetDescriptor()->bInterfaceNumber,
                betop_init,
                sizeof(betop_init));
            m_logger->Log(LogLevel::Info, "GenericHIDController[%04x-%04x] Sent Betop BFM wake-up report (status=%d)", m_device->GetVendor(), m_device->GetProduct(), (int)betop_res);
        }

        m_logger->Log(LogLevel::Info, "GenericHIDController[%04x-%04x] USB joystick successfully opened (%d inputs detected) !", m_device->GetVendor(), m_device->GetProduct(), GetInputCount());
        return Status::Success;
    }

    uint16_t GenericHIDController::GetInputCount()
    {
        return std::min((int)m_joystick_count, CONTROLLER_MAX_INPUTS);
    }

    Status GenericHIDController::ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx)
    {
        HIDJoystickData joystick_data;

        // A report of another collection on the same interface (consumer keys, vendor data) is
        // not input: skipped, at Debug, since it can arrive on every key press.
        if (!m_joystick->parse_data(buffer, (uint16_t)size, &joystick_data))
        {
            m_logger->Log(LogLevel::Debug, "GenericHIDController[%04x-%04x] Report is not joystick input (size=%d)", m_device->GetVendor(), m_device->GetProduct(), size);
            return Status::NothingTodo;
        }

        if (joystick_data.index >= GetInputCount())
        {
            m_logger->Log(LogLevel::Error, "GenericHIDController[%04x-%04x] Unexpected input index %d/%d", m_device->GetVendor(), m_device->GetProduct(), joystick_data.index, GetInputCount());
            return Status::UnexpectedData;
        }

        // The device is opened on a single interface, so the index is the joystick's own.
        *input_idx = joystick_data.index;

        for (int i = 0; i < joystick_data.button_count; i++)
            rawData->buttons[i] = joystick_data.buttons[i];

        rawData->analog[AnalogAxis::Rx] = BaseController::Normalize(joystick_data.rx, -32768, 32767);
        rawData->analog[AnalogAxis::Ry] = BaseController::Normalize(joystick_data.ry, -32768, 32767);
        rawData->analog[AnalogAxis::X] = BaseController::Normalize(joystick_data.x, -32768, 32767);
        rawData->analog[AnalogAxis::Y] = BaseController::Normalize(joystick_data.y, -32768, 32767);
        rawData->analog[AnalogAxis::Z] = BaseController::Normalize(joystick_data.z, -32768, 32767);
        rawData->analog[AnalogAxis::Rz] = BaseController::Normalize(joystick_data.rz, -32768, 32767);
        rawData->analog[AnalogAxis::Slider] = BaseController::Normalize(joystick_data.slider, -32768, 32767);
        rawData->analog[AnalogAxis::Dial] = BaseController::Normalize(joystick_data.dial, -32768, 32767);
        rawData->analog[AnalogAxis::Brake] = BaseController::Normalize(joystick_data.brake, -32768, 32767);
        rawData->analog[AnalogAxis::Accelerator] = BaseController::Normalize(joystick_data.accelerator, -32768, 32767);

        rawData->buttons[DPAD_UP_BUTTON_ID] = joystick_data.hat_switch == HIDJoystickHatSwitch::UP || joystick_data.hat_switch == HIDJoystickHatSwitch::UP_RIGHT || joystick_data.hat_switch == HIDJoystickHatSwitch::UP_LEFT;
        rawData->buttons[DPAD_RIGHT_BUTTON_ID] = joystick_data.hat_switch == HIDJoystickHatSwitch::RIGHT || joystick_data.hat_switch == HIDJoystickHatSwitch::UP_RIGHT || joystick_data.hat_switch == HIDJoystickHatSwitch::DOWN_RIGHT;
        rawData->buttons[DPAD_DOWN_BUTTON_ID] = joystick_data.hat_switch == HIDJoystickHatSwitch::DOWN || joystick_data.hat_switch == HIDJoystickHatSwitch::DOWN_RIGHT || joystick_data.hat_switch == HIDJoystickHatSwitch::DOWN_LEFT;
        rawData->buttons[DPAD_LEFT_BUTTON_ID] = joystick_data.hat_switch == HIDJoystickHatSwitch::LEFT || joystick_data.hat_switch == HIDJoystickHatSwitch::UP_LEFT || joystick_data.hat_switch == HIDJoystickHatSwitch::DOWN_LEFT;

        return Status::Success;
    }
} // namespace controllerlib
