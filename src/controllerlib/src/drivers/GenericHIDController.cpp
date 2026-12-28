#include "controllerlib/drivers/GenericHIDController.h"
#include "HIDReportDescriptor.h"
#include "HIDJoystick.h"
#include <string.h>

namespace controllerlib
{
    constexpr uint8_t UsbDescriptorTypeReport = 0x22;
    constexpr uint8_t UsbRequestGetDescriptor = 0x06;
    constexpr uint8_t UsbRequestSetIdle = 0x0A;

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

        uint8_t buffer[HidReportBufferSize];
        uint16_t size = sizeof(buffer);

        result = m_interfaces[0]->ControlTransferOutput((uint8_t)IUSBEndpoint::Direction::Out | 0x20 | (uint8_t)USB_RECIPIENT_INTERFACE, UsbRequestSetIdle, 0, m_interfaces[0]->GetDescriptor()->bInterfaceNumber, nullptr, 0);
        if (result != Status::Success)
            m_logger->Log(LogLevel::Error, "GenericHIDController[%04x-%04x] SET_IDLE failed, continue anyway ...", m_device->GetVendor(), m_device->GetProduct());

        result = m_interfaces[0]->ControlTransferInput((uint8_t)IUSBEndpoint::Direction::In | (uint8_t)USB_RECIPIENT_INTERFACE, UsbRequestGetDescriptor, (UsbDescriptorTypeReport << 8), m_interfaces[0]->GetDescriptor()->bInterfaceNumber, buffer, &size);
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

        // Motors off, the report Linux's hid-betopff sends at init; #140 reports Betop pads need it.
        if (Support(ControllerFeature::Rumble) && SetRumble(0, RumbleValue{}) != Status::Success)
            m_logger->Log(LogLevel::Warning, "GenericHIDController[%04x-%04x] Rumble off report failed", m_device->GetVendor(), m_device->GetProduct());

        m_logger->Log(LogLevel::Info, "GenericHIDController[%04x-%04x] USB joystick successfully opened (%d inputs detected) !", m_device->GetVendor(), m_device->GetProduct(), GetInputCount());
        return Status::Success;
    }

    uint16_t GenericHIDController::GetInputCount()
    {
        return static_cast<uint16_t>(std::min<int>(m_joystick_count, MaxControllerInputs));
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

        for (uint8_t i = 0; i < joystick_data.button_count; i++)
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
