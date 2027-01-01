#include "controllerlib/drivers/Switch2ProController.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace controllerlib
{
    namespace
    {
        constexpr uint8_t InterfaceClassHid = 0x03;
        constexpr uint8_t InterfaceClassVendor = 0xFF;

        constexpr uint8_t InputReportId = 0x09;
        constexpr size_t InputReportMinSize = 12;

        constexpr size_t MotionLengthOffset = 15;
        constexpr size_t MotionOffset = 16;
        constexpr uint8_t MotionLength = 30; // The only format seen over USB
        constexpr uint16_t MotionSampleMask = 0xFFF;
        constexpr float MotionSamplePeriodS = 0.00125f;
        // A longer gap is a pause, not a movement.
        constexpr uint16_t MotionGapMax = 40;

        constexpr uint8_t OutputReportId = 0x02;
        constexpr size_t OutputReportSize = 64;
        constexpr size_t LeftRumbleOffset = 0x01;
        constexpr size_t RightRumbleOffset = 0x11;
        constexpr std::chrono::milliseconds RumblePeriod{12};
        // SDL's limit, out of 65535: its authors warn that more could damage the controller.
        constexpr uint32_t RumbleAmplitudeMax = 29000;
        // Frequency codes SDL uses. How they relate to Hz is not known, so a game's own are not applied.
        constexpr uint16_t RumbleHighFrequency = 0x187;
        constexpr uint16_t RumbleLowFrequency = 0x112;

        constexpr size_t CommandHeaderSize = 8;
        constexpr size_t ReplyBufferSize = 0x80;

        constexpr uint32_t ReplyTimeoutUs = 300 * 1000;
        constexpr uint32_t ReplyContinuationTimeoutUs = 50 * 1000;
        constexpr uint32_t StaleReplyTimeoutUs = 30 * 1000;

        // Long enough not to trip on a busy console: the controller reports every 4 ms.
        constexpr std::chrono::seconds SilenceBeforeRestart{3};
        constexpr std::chrono::seconds SilenceBeforeRestartMax{60};

        // Factory stick calibration, at the same offset in one flash block per stick.
        constexpr uint32_t LeftStickBlock = 0x13080;
        constexpr uint32_t RightStickBlock = 0x130C0;
        constexpr size_t StickCalibrationOffset = 0x28;
        // A calibration done in the Switch 2's settings, at the start of its block behind a magic
        // number. The addresses are SDL's and Linux's; ndeadly's notes put the right stick at 0x1FC060.
        constexpr uint32_t LeftStickUserBlock = 0x1FC040;
        constexpr uint32_t RightStickUserBlock = 0x1FC080;
        constexpr uint8_t UserCalibrationMagic[] = {0xB2, 0xA1};
        constexpr size_t FlashBlockSize = 0x40;
        constexpr size_t FlashReplyDataOffset = 0x10;

        // A command is its 8-byte header and the number of bytes in header[5].
        constexpr uint8_t StartCommands[][28] = {
            // As SDL does it. 0x15 and 03/07 to 03/09 are pairing commands: they would make the
            // controller forget the user's Switch 2.
            {0x07, 0x91, 0x00, 0x01},
            {0x0C, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x27},
            {0x11, 0x91, 0x00, 0x01},
            {0x0A, 0x91, 0x00, 0x08, 0x00, 0x14, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x35, 0x00, 0x46},
            {0x0C, 0x91, 0x00, 0x04, 0x00, 0x04, 0x00, 0x00, 0x27},
            {0x01, 0x91, 0x00, 0x0C},
            {0x01, 0x91, 0x00, 0x01},
            {0x08, 0x91, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x01},
            // Select input report 0x09, then start sending it over USB.
            {0x03, 0x91, 0x00, 0x0A, 0x00, 0x04, 0x00, 0x00, InputReportId},
            {0x03, 0x91, 0x00, 0x0D, 0x00, 0x08, 0x00, 0x00, 0x01, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},
        };

        uint16_t First12(const uint8_t *data) { return static_cast<uint16_t>(data[0] | ((data[1] & 0x0F) << 8)); }
        uint16_t Second12(const uint8_t *data) { return static_cast<uint16_t>((data[1] >> 4) | (data[2] << 4)); }

        int32_t Signed32(const uint8_t *data) { return static_cast<int32_t>(data[0] | (data[1] << 8) | (data[2] << 16) | (static_cast<uint32_t>(data[3]) << 24)); }

        void EncodeRumble(uint8_t *data, uint8_t counter, const RumbleActuator &actuator)
        {
            const uint32_t high = BaseController::ScaleAmplitude(actuator.amp_high, RumbleAmplitudeMax);
            const uint32_t low = BaseController::ScaleAmplitude(actuator.amp_low, RumbleAmplitudeMax);

            data[0] = static_cast<uint8_t>(0x50 | (counter & 0x0F));
            data[1] = static_cast<uint8_t>(RumbleHighFrequency & 0xFF);
            data[2] = static_cast<uint8_t>(((high >> 4) & 0xFC) | (RumbleHighFrequency >> 8));
            data[3] = static_cast<uint8_t>((high >> 12) | ((RumbleLowFrequency & 0x0F) << 4));
            data[4] = static_cast<uint8_t>((low & 0xC0) | (RumbleLowFrequency >> 4));
            data[5] = static_cast<uint8_t>(low >> 8);
        }

        bool IsPlausible(const Switch2ProController::AxisCalibration &axis)
        {
            return axis.neutral != 0 && axis.neutral != 0xFFF && axis.max != 0 && axis.min != 0;
        }

        // Each interface has one endpoint per direction, but not in the first slot: the command
        // endpoints are number 2.
        IUSBEndpoint *FindEndpoint(IUSBInterface &interface, IUSBEndpoint::Direction direction)
        {
            constexpr uint8_t EndpointSlots = 15;
            for (uint8_t slot = 0; slot < EndpointSlots; slot++)
            {
                if (IUSBEndpoint *endpoint = interface.GetEndpoint(direction, slot))
                    return endpoint;
            }
            return nullptr;
        }

        float NormalizeAxis(uint16_t raw, const Switch2ProController::AxisCalibration &axis)
        {
            return BaseController::Normalize(raw, axis.neutral - axis.min, axis.neutral + axis.max, axis.neutral);
        }
    } // namespace

    Switch2ProController::Switch2ProController(std::unique_ptr<IUSBDevice> &&device, const ControllerConfig &config, std::unique_ptr<ILogger> &&logger)
        : BaseController(std::move(device), config, std::move(logger))
    {
    }

    Status Switch2ProController::OpenInterfaces()
    {
        Status result = m_device->Open();
        if (result != Status::Success)
            return result;

        for (auto &&interface : m_device->GetInterfaces())
        {
            const uint8_t interface_class = interface->GetDescriptor()->bInterfaceClass;
            if (interface_class != InterfaceClassHid && interface_class != InterfaceClassVendor)
                continue;

            result = interface->Open();
            if (result != Status::Success)
                return result;

            IUSBEndpoint *in = FindEndpoint(*interface, IUSBEndpoint::Direction::In);
            IUSBEndpoint *out = FindEndpoint(*interface, IUSBEndpoint::Direction::Out);

            for (IUSBEndpoint *endpoint : {in, out})
            {
                if (endpoint == nullptr)
                {
                    m_logger->Log(LogLevel::Error, "Switch2Pro: interface class 0x%02X lacks an endpoint (in: %d, out: %d)", interface_class, in != nullptr, out != nullptr);
                    return Status::InvalidEndpoint;
                }

                result = endpoint->Open();
                if (result != Status::Success)
                    return result;
            }

            m_interfaces.push_back(interface.get());

            // Only the reports go through the pipes: BaseController polls every input pipe.
            if (interface_class == InterfaceClassHid)
            {
                m_in_pipes.push_back(in);
                m_out_pipes.push_back(out);
            }
            else
            {
                m_command_in = in;
                m_command_out = out;
            }
        }

        if (m_in_pipes.empty() || m_command_in == nullptr)
        {
            m_logger->Log(LogLevel::Error, "Switch2Pro: the HID and the command interface are both needed (HID: %d, command: %d)", m_in_pipes.empty() ? 0 : 1, m_command_in == nullptr ? 0 : 1);
            return Status::NoInterfaces;
        }

        return Status::Success;
    }

    Status Switch2ProController::Initialize()
    {
        Status result = BaseController::Initialize();
        if (result != Status::Success)
            return result;

        DiscardReplies(StaleReplyTimeoutUs);
        ReadCalibration("left", LeftStickBlock, LeftStickUserBlock, &m_left_calibration);
        ReadCalibration("right", RightStickBlock, RightStickUserBlock, &m_right_calibration);

        const int acknowledged = StartReports();
        m_logger->Log(LogLevel::Info, "Switch2Pro: %d/%d start commands acknowledged", acknowledged, static_cast<int>(std::size(StartCommands)));
        if (acknowledged == 0)
            return Status::ReadFailed;

        // Until the console has given the pad a player number; unlit, it looks switched off.
        (void)SetPlayerLed(0, 0);

        m_last_report = std::chrono::steady_clock::now();
        m_restart_delay = SilenceBeforeRestart;
        return Status::Success;
    }

    int Switch2ProController::StartReports()
    {
        uint8_t reply[ReplyBufferSize];
        int acknowledged = 0;
        for (const auto &command : StartCommands)
        {
            if (Command(command, CommandHeaderSize + command[5], reply, sizeof(reply)) != 0)
                acknowledged++;
            else if (acknowledged == 0)
                break; // Nobody is answering: do not spend seconds on each of the others.
        }
        return acknowledged;
    }

    size_t Switch2ProController::ReadReply(uint8_t *reply, size_t reply_size, uint32_t timeout_us)
    {
        const size_t packet_size = m_command_in->GetDescriptor()->wMaxPacketSize;
        size_t total = 0;
        while (total < reply_size)
        {
            size_t size = reply_size - total;
            if (m_command_in->Read(reply + total, &size, total == 0 ? timeout_us : ReplyContinuationTimeoutUs) != Status::Success)
                break;

            total += size;
            if (size < packet_size)
                break;
        }
        return total;
    }

    void Switch2ProController::DiscardReplies(uint32_t timeout_us)
    {
        uint8_t reply[ReplyBufferSize];
        for (int i = 0; i < 8 && ReadReply(reply, sizeof(reply), timeout_us) != 0; i++)
            m_logger->Log(LogLevel::Debug, "Switch2Pro: discarded a reply to %02X/%02X", reply[0], reply[3]);
    }

    size_t Switch2ProController::Command(const uint8_t *command, size_t size, uint8_t *reply, size_t reply_size)
    {
        // Replies can come late or not at all, above all after a restart: only one that names
        // this command and subcommand counts.
        for (int attempt = 0; attempt < 3; attempt++)
        {
            if (m_command_out->Write(command, size) != Status::Success)
                return 0;

            for (int i = 0; i < 5; i++)
            {
                const size_t received = ReadReply(reply, reply_size, ReplyTimeoutUs);
                if (received == 0)
                    break;
                if (received >= CommandHeaderSize && reply[0] == command[0] && reply[3] == command[3])
                    return received;
            }
            m_logger->Log(LogLevel::Warning, "Switch2Pro: no reply to command %02X/%02X (attempt %d)", command[0], command[3], attempt + 1);
        }
        return 0;
    }

    bool Switch2ProController::ReadFlashBlock(uint32_t address, uint8_t *block)
    {
        const uint8_t command[16] = {0x02, 0x91, 0x00, 0x01, 0x00, 0x08, 0x00, 0x00,
                                     0x00, 0x00, 0x00, 0x00,
                                     static_cast<uint8_t>(address), static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address >> 16), static_cast<uint8_t>(address >> 24)};

        // The reply repeats the address: a late one for the other stick has the same command bytes.
        for (int attempt = 0; attempt < 3; attempt++)
        {
            uint8_t reply[ReplyBufferSize];
            const size_t size = Command(command, sizeof(command), reply, sizeof(reply));
            if (size == 0)
                return false;

            if (size >= FlashReplyDataOffset + FlashBlockSize && std::memcmp(&reply[12], &command[12], 4) == 0)
            {
                std::memcpy(block, &reply[FlashReplyDataOffset], FlashBlockSize);
                return true;
            }
            DiscardReplies(StaleReplyTimeoutUs);
        }
        return false;
    }

    // The user block is only asked for from a controller that answered: a silent one costs seconds per read.
    void Switch2ProController::ReadCalibration(const char *name, uint32_t factory_address, uint32_t user_address, StickCalibration *calibration)
    {
        const auto parse = [](const uint8_t *data) {
            return StickCalibration{
                .x = {First12(&data[0]), First12(&data[3]), First12(&data[6])},
                .y = {Second12(&data[0]), Second12(&data[3]), Second12(&data[6])},
            };
        };
        const auto plausible = [](const StickCalibration &read) { return IsPlausible(read.x) && IsPlausible(read.y); };

        uint8_t block[FlashBlockSize];
        if (!ReadFlashBlock(factory_address, block))
        {
            m_logger->Log(LogLevel::Warning, "Switch2Pro: no %s stick calibration, using nominal values", name);
            return;
        }
        const StickCalibration factory = parse(&block[StickCalibrationOffset]);

        if (ReadFlashBlock(user_address, block) && std::memcmp(block, UserCalibrationMagic, sizeof(UserCalibrationMagic)) == 0)
        {
            const StickCalibration user = parse(&block[sizeof(UserCalibrationMagic)]);
            if (plausible(user))
            {
                *calibration = user;
                m_logger->Log(LogLevel::Info, "Switch2Pro: %s stick user calibration read (neutral %u, %u)", name, user.x.neutral, user.y.neutral);
                return;
            }
        }

        if (!plausible(factory))
        {
            m_logger->Log(LogLevel::Warning, "Switch2Pro: no %s stick calibration, using nominal values", name);
            return;
        }
        *calibration = factory;
        m_logger->Log(LogLevel::Info, "Switch2Pro: %s stick factory calibration read (neutral %u, %u)", name, factory.x.neutral, factory.y.neutral);
    }

    Status Switch2ProController::ReadInput(NormalizedButtonData *normalData, uint16_t *input_idx, uint32_t timeout_us)
    {
        const Status result = BaseController::ReadInput(normalData, input_idx, timeout_us);
        const auto now = std::chrono::steady_clock::now();

        if (result == Status::Success)
        {
            m_last_report = now;
            m_restart_delay = SilenceBeforeRestart;
        }
        else if (result == Status::Timeout && now - m_last_report >= m_restart_delay)
        {
            m_logger->Log(LogLevel::Warning, "Switch2Pro: no input for %d seconds, starting the reports again", static_cast<int>(m_restart_delay.count()));
            // Acknowledged but still silent: the commands get through and only the input endpoint is stuck.
            const int acknowledged = StartReports();
            m_logger->Log(LogLevel::Warning, "Switch2Pro: %d/%d start commands acknowledged", acknowledged, static_cast<int>(std::size(StartCommands)));
            (void)SetPlayerLed(0, m_player_idx); // Lost along with the reports
            m_restart_delay = std::min(m_restart_delay * 2, SilenceBeforeRestartMax);
            m_last_report = std::chrono::steady_clock::now();
        }

        SendRumble();
        return result;
    }

    // The motors only keep going while they are told to, so an active effect is repeated.
    void Switch2ProController::SendRumble()
    {
        if (m_out_pipes.empty() || (!m_rumble_changed && !m_rumble.IsActive()))
            return;

        const auto now = std::chrono::steady_clock::now();
        if (now - m_last_rumble < RumblePeriod)
            return;

        uint8_t report[OutputReportSize]{OutputReportId};
        EncodeRumble(&report[LeftRumbleOffset], m_rumble_counter, m_rumble.left);
        EncodeRumble(&report[RightRumbleOffset], m_rumble_counter, m_rumble.right);

        if (m_out_pipes[0]->WriteNoWait(report, sizeof(report)) != Status::Success)
            return;

        m_rumble_counter++;
        m_rumble_changed = false;
        m_last_rumble = now;
    }

    // The layout and the axes are SDL's.
    void Switch2ProController::ParseMotion(const uint8_t *data)
    {
        constexpr float AccelScale = 8.0f * StandardGravity / 2147483648.0f; // Full scale is 8 g
        constexpr float ComponentScale = 2.0f / 0x1FFFFFF;

        m_motion.accel[0] = static_cast<float>(Signed32(&data[0x10])) * AccelScale;
        m_motion.accel[1] = static_cast<float>(Signed32(&data[0x18])) * AccelScale;
        m_motion.accel[2] = -static_cast<float>(Signed32(&data[0x14])) * AccelScale;

        // The largest component is left out and the other three are relative to it.
        const uint32_t packed[3] = {
            static_cast<uint32_t>((data[5] >> 1) | (data[6] << 7) | (data[7] << 15) | ((data[8] & 0x03) << 23)),
            static_cast<uint32_t>(data[9] | (data[10] << 8) | (data[11] << 16) | ((data[12] & 0x01) << 24)),
            static_cast<uint32_t>((data[12] >> 7) | (data[13] << 1) | (data[14] << 9) | (data[15] << 17)),
        };
        const int largest = ((data[4] & 0x03) + 1) % 4;

        float current[4];
        current[largest] = 1.0f;
        for (int i = 0; i < 3; i++)
            current[(largest + 1 + i) % 4] = static_cast<float>(packed[i]) * ComponentScale - 1.0f;

        const float length = std::sqrt(current[0] * current[0] + current[1] * current[1] + current[2] * current[2] + current[3] * current[3]);
        for (float &component : current)
            component /= length;

        const uint16_t sample = First12(data);
        const uint16_t elapsed = (sample - m_motion_sample) & MotionSampleMask;
        if (m_motion_started && elapsed == 0)
            return;

        const float *last = m_orientation;
        const float turn[4] = {
            current[0] * last[0] + current[1] * last[1] + current[2] * last[2] + current[3] * last[3],
            current[1] * last[0] - current[0] * last[1] - current[2] * last[3] + current[3] * last[2],
            current[2] * last[0] - current[0] * last[2] + current[1] * last[3] - current[3] * last[1],
            current[3] * last[0] - current[0] * last[3] - current[1] * last[2] + current[2] * last[1],
        };

        // A few milliseconds of turning, so twice the vector part is the angle. A quaternion and its
        // negative are the same orientation, hence the sign.
        const bool usable = m_motion_started && elapsed <= MotionGapMax;
        const float rate = usable ? std::copysign(2.0f, turn[0]) / (static_cast<float>(elapsed) * MotionSamplePeriodS) : 0.0f;
        m_motion.gyro[0] = turn[3] * rate;
        m_motion.gyro[1] = -turn[1] * rate;
        m_motion.gyro[2] = turn[2] * rate;

        if (!m_motion_started)
            m_logger->Log(LogLevel::Info, "Switch2Pro: motion data is coming in");

        std::copy(std::begin(current), std::end(current), m_orientation);
        m_motion_sample = sample;
        m_motion_started = true;
    }

    Status Switch2ProController::ParseData(uint8_t *buffer, size_t size, RawInputData *rawData, uint16_t *input_idx)
    {
        *input_idx = 0;

        if (size < InputReportMinSize)
            return Status::UnexpectedData;
        if (buffer[0] != InputReportId)
            return Status::NothingTodo;

        constexpr struct
        {
            uint8_t offset;
            uint8_t mask;
            PinId pin;
        } Buttons[] = {
            {3, 0x01, 1},  // B
            {3, 0x02, 2},  // A
            {3, 0x04, 3},  // Y
            {3, 0x08, 4},  // X
            {3, 0x10, 5},  // R
            {3, 0x20, 6},  // ZR
            {3, 0x40, 7},  // Plus
            {3, 0x80, 8},  // Right stick
            {4, 0x10, 9},  // L
            {4, 0x20, 10}, // ZL
            {4, 0x40, 11}, // Minus
            {4, 0x80, 12}, // Left stick
            {5, 0x01, 13}, // Home
            {5, 0x02, 14}, // Capture
            {5, 0x04, 15}, // GR
            {5, 0x08, 16}, // GL
            {5, 0x10, 17}, // C
            {4, 0x01, DPAD_DOWN_BUTTON_ID},
            {4, 0x02, DPAD_RIGHT_BUTTON_ID},
            {4, 0x04, DPAD_LEFT_BUTTON_ID},
            {4, 0x08, DPAD_UP_BUTTON_ID},
        };

        for (const auto &button : Buttons)
            rawData->buttons[button.pin] = (buffer[button.offset] & button.mask) != 0;

        // The controller counts up as positive, the library down.
        rawData->analog[AnalogAxis::X] = NormalizeAxis(First12(&buffer[6]), m_left_calibration.x);
        rawData->analog[AnalogAxis::Y] = -NormalizeAxis(Second12(&buffer[6]), m_left_calibration.y);
        rawData->analog[AnalogAxis::Z] = NormalizeAxis(First12(&buffer[9]), m_right_calibration.x);
        rawData->analog[AnalogAxis::Rz] = -NormalizeAxis(Second12(&buffer[9]), m_right_calibration.y);

        if (size >= MotionOffset + MotionLength && buffer[MotionLengthOffset] == MotionLength)
            ParseMotion(&buffer[MotionOffset]);
        rawData->motion = m_motion;

        return Status::Success;
    }

    // Sent by SendRumble, on this same thread.
    Status Switch2ProController::SetRumble(uint16_t input_idx, const RumbleValue &rumble)
    {
        if (input_idx != 0)
            return Status::InvalidIndex;

        m_rumble = rumble;
        m_rumble_changed = true;
        return Status::Success;
    }

    // Runs on the input thread, so the reply is not waited for: it sometimes takes a second.
    Status Switch2ProController::SetPlayerLed(uint16_t input_idx, uint8_t player_idx)
    {
        constexpr uint8_t Patterns[] = {0x1, 0x3, 0x7, 0xF, 0x9, 0x5, 0xD, 0x6};

        if (input_idx != 0 || player_idx >= std::size(Patterns))
            return Status::InvalidIndex;

        m_player_idx = player_idx;
        DiscardReplies(0);

        const uint8_t command[16] = {0x09, 0x91, 0x00, 0x07, 0x00, 0x08, 0x00, 0x00, Patterns[player_idx]};
        return m_command_out->Write(command, sizeof(command));
    }
} // namespace controllerlib
