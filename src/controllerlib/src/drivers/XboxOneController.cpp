#include "controllerlib/drivers/XboxOneController.h"
#include <vector>

namespace controllerlib
{
    // https://github.com/torvalds/linux/blob/master/drivers/input/joystick/xpad.c
    constexpr uint8_t GipCmdAck = 0x01;
    constexpr uint8_t GipCmdAnnounce = 0x02;
    constexpr uint8_t GipCmdStatus = 0x03;
    constexpr uint8_t GipCmdIdentify = 0x04;
    constexpr uint8_t GipCmdPower = 0x05;
    constexpr uint8_t GipCmdAuthenticate = 0x06;
    constexpr uint8_t GipCmdVirtualKey = 0x07;
    constexpr uint8_t GipCmdAudioControl = 0x08;
    constexpr uint8_t GipCmdRumble = 0x09;
    constexpr uint8_t GipCmdLed = 0x0a;
    constexpr uint8_t GipCmdFirmware = 0x0c;
    constexpr uint8_t GipCmdInput = 0x20;

    constexpr uint8_t GipSeq0 = 0x00;

    constexpr uint8_t GipOptAck = 0x10;
    constexpr uint8_t GipOptInternal = 0x20;

    constexpr uint8_t GipPwrOn = 0x00;
    constexpr uint8_t GipLedOn = 0x01;

    constexpr uint8_t GipMotorR = (1 << 0);
    constexpr uint8_t GipMotorL = (1 << 1);
    constexpr uint8_t GipMotorRt = (1 << 2);
    constexpr uint8_t GipMotorLt = (1 << 3);
    constexpr uint8_t GipMotorAll = (GipMotorR | GipMotorL | GipMotorRt | GipMotorLt);

    // A vibration level is a percentage, not a byte: anything above 100 is out of protocol.
    constexpr uint8_t GipMotorLevelMax = 100;

    /*
    How to find correct init sequence ?
        1. Use wireshark to capture the USB traffic
        2. Apply filter: "usb.src == host and usb.endpoint_address == 1" to filter the USB traffic
        3. Find to correct sequence
    */

    /*
        "Sequences" seems important for some controllers (Like PDP)
        Linux controller hardcode the sequence to 0, however some controller like the PDP (0e6f:02de and 0e6f:0316) need to have an incremental sequence during init.
    */

    static const uint8_t xboxone_hori_pdp_ack_id_3a[] = {
        GipCmdAck, GipOptInternal, GipSeq0, 9,
        0x00, GipCmdIdentify, GipOptInternal, 0x3a, 0x00, 0x00, 0x00, 0x80, 0x00};

    static const uint8_t xboxone_identify[] = {
        GipCmdIdentify, GipOptInternal, GipSeq0, 0x00};

    static const uint8_t xboxone_pdp_ack_id_22[] = {
        GipCmdAck, GipOptInternal, GipSeq0, 9,
        0x00, GipCmdIdentify, GipOptInternal, 0x22, 0x01, 0x00, 0x00, 0x12, 0x00};

    static const uint8_t xboxone_power_on[] = {
        GipCmdPower, GipOptInternal, GipSeq0, 1, GipPwrOn};

    static const uint8_t xboxone_s_init[] = {
        GipCmdPower, GipOptInternal, GipSeq0, 0x0f, 0x06};

    static const uint8_t extra_input_packet_init[] = {
        0x4d, 0x10, GipSeq0, 0x02, 0x07, 0x00};

    static const uint8_t xboxone_pdp_led_on[] = {
        GipCmdLed, GipOptInternal, GipSeq0, 3, 0x00, GipLedOn, 0x14};

    static const uint8_t xboxone_pdp_auth0[] = {// This one is need for 0e6f:02de and 0e6f:0316 and maybe some others ?
                                                GipCmdAuthenticate, 0xa0, GipSeq0, 0x00, 0x92, 0x02};

    static const uint8_t xboxone_pdp_auth[] = {
        GipCmdAuthenticate, GipOptInternal, GipSeq0, 2, 0x01, 0x00};

    // Seq on rumble can be reset to 1
    static const uint8_t xboxone_rumblebegin_init[] = {
        GipCmdRumble, 0x00, GipSeq0, 9,
        0x00, GipMotorAll, 0x00, 0x00, 0x1D, 0x1D, 0xFF, 0x00, 0x00};

    static const uint8_t xboxone_rumbleend_init[] = {
        GipCmdRumble, 0x00, GipSeq0, 9,
        0x00, GipMotorAll, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

    struct xboxone_init_packet
    {
        uint16_t idVendor;
        uint16_t idProduct;
        const uint8_t *data;
        int16_t len;
    };

#define XBOXONE_INIT_PKT(_vid, _pid, _data) \
    {                                       \
        .idVendor = (_vid),                 \
        .idProduct = (_pid),                \
        .data = (_data),                    \
        .len = sizeof(_data),               \
    }

    static const struct xboxone_init_packet xboxone_init_packets[] = {
        XBOXONE_INIT_PKT(0x0e6f, 0x02ea, xboxone_identify),      // sys-con add: 0e6f-02ea
        XBOXONE_INIT_PKT(0x0e6f, 0x02ea, xboxone_pdp_ack_id_22), // sys-con add: 0e6f-02ea
        XBOXONE_INIT_PKT(0x0e6f, 0x0165, xboxone_hori_pdp_ack_id_3a),
        XBOXONE_INIT_PKT(0x0f0d, 0x0067, xboxone_hori_pdp_ack_id_3a),
        XBOXONE_INIT_PKT(0x0000, 0x0000, xboxone_power_on),
        XBOXONE_INIT_PKT(0x045e, 0x02ea, xboxone_s_init),
        XBOXONE_INIT_PKT(0x045e, 0x0b00, xboxone_s_init),
        XBOXONE_INIT_PKT(0x045e, 0x0b00, extra_input_packet_init),
        XBOXONE_INIT_PKT(0x0e6f, 0x0000, xboxone_pdp_led_on),
        XBOXONE_INIT_PKT(0x0f0d, 0x01b2, xboxone_pdp_led_on),
        XBOXONE_INIT_PKT(0x20d6, 0xa01a, xboxone_pdp_led_on),
        XBOXONE_INIT_PKT(0x10f5, 0x7114, xboxone_pdp_led_on),
        XBOXONE_INIT_PKT(0x0e6f, 0x0000, xboxone_pdp_auth0), // sys-con add: 0e6f-02de and 0e6f-0316
        XBOXONE_INIT_PKT(0x0e6f, 0x0000, xboxone_pdp_auth),
        XBOXONE_INIT_PKT(0x0f0d, 0x01b2, xboxone_pdp_auth),
        XBOXONE_INIT_PKT(0x20d6, 0xa01a, xboxone_pdp_auth),
        XBOXONE_INIT_PKT(0x10f5, 0x7114, xboxone_pdp_auth),
        XBOXONE_INIT_PKT(0x2dc8, 0x0000, xboxone_pdp_auth), // sys-con add: 2dc8-2008
        XBOXONE_INIT_PKT(0x24c6, 0x541a, xboxone_rumblebegin_init),
        XBOXONE_INIT_PKT(0x24c6, 0x542a, xboxone_rumblebegin_init),
        XBOXONE_INIT_PKT(0x24c6, 0x543a, xboxone_rumblebegin_init),
        XBOXONE_INIT_PKT(0x24c6, 0x541a, xboxone_rumbleend_init),
        XBOXONE_INIT_PKT(0x24c6, 0x542a, xboxone_rumbleend_init),
        XBOXONE_INIT_PKT(0x24c6, 0x543a, xboxone_rumbleend_init),
    };

    XboxOneController::XboxOneController(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, std::unique_ptr<ILogger> &&logger)
        : BaseController(std::move(device), config, std::move(logger))
    {
    }

    XboxOneController::~XboxOneController()
    {
    }

    Status XboxOneController::Initialize()
    {
        Status result = BaseController::Initialize();
        if (result != Status::Success)
            return result;

        return SendInitBytes(0);
    }

    void XboxOneController::DecodeInput(const XboxOneButtonData &report, RawInputData *rawData)
    {
        rawData->buttons[1] = report.button1;
        rawData->buttons[2] = report.button2;
        rawData->buttons[3] = report.button3;
        rawData->buttons[4] = report.button4;
        rawData->buttons[5] = report.button5;
        rawData->buttons[6] = report.button6;
        rawData->buttons[7] = report.button7;
        rawData->buttons[8] = report.button8;
        rawData->buttons[9] = report.button9;
        rawData->buttons[10] = report.button10;
        rawData->buttons[11] = report.button11;

        rawData->analog[AnalogAxis::Rx] = BaseController::Normalize(report.trigger_left, 0, 1023);
        rawData->analog[AnalogAxis::Ry] = BaseController::Normalize(report.trigger_right, 0, 1023);

        rawData->analog[AnalogAxis::X] = BaseController::Normalize(report.stick_left_x, -32768, 32767);
        rawData->analog[AnalogAxis::Y] = BaseController::Normalize(-report.stick_left_y, -32768, 32767);
        rawData->analog[AnalogAxis::Z] = BaseController::Normalize(report.stick_right_x, -32768, 32767);
        rawData->analog[AnalogAxis::Rz] = BaseController::Normalize(-report.stick_right_y, -32768, 32767);

        rawData->buttons[DPAD_UP_BUTTON_ID] = report.dpad_up;
        rawData->buttons[DPAD_RIGHT_BUTTON_ID] = report.dpad_right;
        rawData->buttons[DPAD_DOWN_BUTTON_ID] = report.dpad_down;
        rawData->buttons[DPAD_LEFT_BUTTON_ID] = report.dpad_left;
    }

    Status XboxOneController::ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx)
    {
        (void)input_idx;

        // buttonData->type is the first byte of the report; it must be present before we read it.
        if (size < sizeof(XboxOneButtonData::type))
            return Status::UnexpectedData;

        XboxOneButtonData *buttonData = reinterpret_cast<XboxOneButtonData *>(buffer);

        if (buttonData->type == GipCmdInput) // Button data
        {
            if (size < sizeof(XboxOneButtonData))
            {
                m_logger->Log(LogLevel::Error, "XboxOneController[%04x-%04x] Unexpected data size (%d < %d)", m_device->GetVendor(), m_device->GetProduct(), size, sizeof(XboxOneButtonData));
                return Status::UnexpectedData;
            }

            DecodeInput(*buttonData, &m_raw_input);

            *rawData = m_raw_input;

            return Status::Success;
        }
        else if (buttonData->type == GipCmdVirtualKey) // Mode button (XBOX center button)
        {
            if (size < 6)
            {
                m_logger->Log(LogLevel::Error, "XboxOneController[%04x-%04x] Unexpected data size (%d < 6)", m_device->GetVendor(), m_device->GetProduct(), size);
                return Status::UnexpectedData;
            }

            m_raw_input.buttons[12] = buffer[4];

            if (buffer[1] == (GipOptAck | GipOptInternal))
            {
                Status result = WriteAckModeReport(*input_idx, buffer[2]);
                if (result != Status::Success)
                    return result;
            }

            *rawData = m_raw_input;

            return Status::Success;
        }

        return Status::NothingTodo;
    }

    Status XboxOneController::SendInitBytes(uint16_t input_idx)
    {
        uint8_t packet_seq = 1;

        if (m_out_pipes.size() <= input_idx)
            return Status::Success;

        for (size_t i = 0; i < sizeof(xboxone_init_packets) / sizeof(struct xboxone_init_packet); i++)
        {
            std::vector<uint8_t> bufferOut;

            if (xboxone_init_packets[i].idVendor != 0 && xboxone_init_packets[i].idVendor != m_device->GetVendor())
                continue;
            if (xboxone_init_packets[i].idProduct != 0 && xboxone_init_packets[i].idProduct != m_device->GetProduct())
                continue;

            bufferOut = std::vector<uint8_t>(xboxone_init_packets[i].data, xboxone_init_packets[i].data + xboxone_init_packets[i].len);

            // Make sure packet sequence is incremented (Otherwise some controller will not work) (Like PDP)
            bufferOut.data()[2] = packet_seq++;

            Status result = m_out_pipes[input_idx]->Write(bufferOut.data(), bufferOut.size());
            if (result != Status::Success)
                return result;

            /* This part of the code is needed to unqueue messages on certains controller (Like PDP)
               Otherwise, the controller might not work
            */
            uint8_t bufferIn[256];
            size_t size = sizeof(bufferIn);
            (void)m_in_pipes[input_idx]->Read(bufferIn, &size, 250 * 1000); // 250ms timeout
        }

        return Status::Success;
    }

    Status XboxOneController::WriteAckModeReport(uint16_t input_idx, uint8_t sequence)
    {
        uint8_t report[] = {
            GipCmdAck, GipOptInternal,
            sequence,
            9, 0x00, GipCmdVirtualKey, GipOptInternal, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00};

        if (m_out_pipes.size() <= input_idx)
            return Status::Success;

        return m_out_pipes[input_idx]->Write(report, sizeof(report));
    }

    Status XboxOneController::SetRumble(uint16_t input_idx, const RumbleValue &rumble)
    {
        if (m_out_pipes.size() <= input_idx)
            return Status::InvalidIndex;

        if (++m_rumble_sequence == GipSeq0)
            m_rumble_sequence++;

        /* The last byte is the repeat count: with 0 the effect plays the on-period once and
           dies, and nothing resends it while the game holds the same amplitude. */
        const uint8_t rumble_data[]{
            GipCmdRumble, 0x00, m_rumble_sequence, 9,
            0x00, GipMotorAll,
            0x00, 0x00,
            (uint8_t)ScaleAmplitude(rumble.LowAmplitude(), GipMotorLevelMax),
            (uint8_t)ScaleAmplitude(rumble.HighAmplitude(), GipMotorLevelMax),
            0xff, 0x00, 0xff};

        return m_out_pipes[input_idx]->Write(rumble_data, sizeof(rumble_data));
    }
} // namespace controllerlib
