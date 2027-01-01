#include "Config.h"

#include "Log.h"
#include "ini.h"
#include <algorithm>

#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <string_view>
#include <chrono>

using namespace controllerlib;

// _WIN32, not WIN32: MSVC always defines the former, while the latter only appears if
// windows.h or the build system happens to define it. Under MSBuild it did; under Ninja
// or a bare compiler invocation it does not, and the file then failed to link.
#ifdef _WIN32
    #define strtok_r                       strtok_s
    #define gmtime_r(time, result)         gmtime_s(result, time)
#endif

namespace syscon
{
    namespace
    {
        std::string ToLower(const std::string &str)
        {
            std::string result = "";
            for (char ch : str)
                result += tolower(ch);
            return result;
        }

        bool EqualsIgnoreCase(std::string_view a, std::string_view b)
        {
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y)
                                                      { return tolower(static_cast<unsigned char>(x)) == tolower(static_cast<unsigned char>(y)); });
        }

        // One section of config.ini, and the config its lines are parsed into.
        struct IniSection
        {
            IniSection(const std::string &section_name, ControllerSettings *config) : name(ToLower(section_name)), controller(config) {}
            IniSection(const std::string &section_name, GlobalConfig *config) : name(ToLower(section_name)), global(config) {}

            std::string name;
            ControllerSettings *controller = nullptr;
            GlobalConfig *global = nullptr;
            bool found = false;
        };

        constexpr struct
        {
            std::string_view name;
            GamepadButton button;
        } ButtonNames[] = {
            {"b", GamepadButton::B},
            {"a", GamepadButton::A},
            {"x", GamepadButton::X},
            {"y", GamepadButton::Y},
            {"lstick_click", GamepadButton::LeftStickClick},
            {"lstick_left", GamepadButton::LeftStickLeft},
            {"lstick_right", GamepadButton::LeftStickRight},
            {"lstick_up", GamepadButton::LeftStickUp},
            {"lstick_down", GamepadButton::LeftStickDown},
            {"rstick_click", GamepadButton::RightStickClick},
            {"rstick_left", GamepadButton::RightStickLeft},
            {"rstick_right", GamepadButton::RightStickRight},
            {"rstick_up", GamepadButton::RightStickUp},
            {"rstick_down", GamepadButton::RightStickDown},
            {"l", GamepadButton::L},
            {"r", GamepadButton::R},
            {"zl", GamepadButton::ZL},
            {"zr", GamepadButton::ZR},
            {"minus", GamepadButton::Minus},
            {"plus", GamepadButton::Plus},
            {"dpad_up", GamepadButton::DpadUp},
            {"dpad_right", GamepadButton::DpadRight},
            {"dpad_down", GamepadButton::DpadDown},
            {"dpad_left", GamepadButton::DpadLeft},
            {"capture", GamepadButton::Capture},
            {"home", GamepadButton::Home},
        };

        GamepadButton ParseButton(const char *name)
        {
            std::string nameStr = ToLower(name);

            for (const auto &entry : ButtonNames)
            {
                if (nameStr == entry.name)
                    return entry.button;
            }

            return GamepadButton::None;
        }

        uint32_t ParseColor(const char *value)
        {
            uint32_t color = 0x000000FF;

            if (value[0] == '#')
                value = &value[1];

            if (strlen(value) == 8) // R G B A
            {
                color = strtoul(value, nullptr, 16);
            }
            else if (strlen(value) == 6) // R G B
            {
                color = (strtoul(value, nullptr, 16) << 8) | 0xFF;
            }
            else
            {
                LogError("Invalid color value: %s (Invalid length (Expecting 8 or 6 got %zu))", value, strlen(value));
            }

            return color;
        }

        constexpr struct
        {
            std::string_view name;
            AnalogAxis axis;
        } AxisNames[] = {
            {"x", AnalogAxis::X},
            {"y", AnalogAxis::Y},
            {"z", AnalogAxis::Z},
            {"rz", AnalogAxis::Rz},
            {"rx", AnalogAxis::Rx},
            {"ry", AnalogAxis::Ry},
            {"slider", AnalogAxis::Slider},
            {"dial", AnalogAxis::Dial},
            {"brake", AnalogAxis::Brake},
            {"accelerator", AnalogAxis::Accelerator},
            {"none", AnalogAxis::Unknown},
        };

        bool ParseAnalogBinding(const std::string &cfg, ControllerAnalogConfig *analogCfg)
        {
            std::string stickcfg = ToLower(cfg);

            analogCfg->bind = AnalogAxis::Unknown;
            analogCfg->sign = stickcfg[0] == '-' ? -1.0f : 1.0f;

            if (stickcfg[0] == '-' || stickcfg[0] == '+')
                stickcfg = stickcfg.substr(1);

            for (const auto &entry : AxisNames)
            {
                if (stickcfg == entry.name)
                {
                    analogCfg->bind = entry.axis;
                    return true;
                }
            }

            return false;
        }

        // One or two buttons; an unused second button stays NONE.
        bool ParseHotKey(const char *value, GamepadButton hotkeys[2])
        {
            hotkeys[0] = hotkeys[1] = GamepadButton::None;

            char *context;
            char *tok = strtok_r(const_cast<char *>(value), "+", &context);

            for (int i = 0; i < 2; i++)
            {
                if (tok == nullptr)
                    break;

                hotkeys[i] = ParseButton(tok);
                if (hotkeys[i] == GamepadButton::None)
                    return false;

                tok = strtok_r(nullptr, "+", &context);
            }

            return hotkeys[0] != GamepadButton::None && tok == nullptr;
        }

        /*
            A combo is keyed by the button it simulates, so a later layer ([profile], [vid-pid])
            replaces the [default] one instead of adding a second, and an empty value removes it.
            The combos stay packed: the input path stops at the first empty slot.
        */
        void SetCombo(ControllerConfig *config, GamepadButton simulated, const char *value)
        {
            auto &combos = config->simulate_combos;
            int slot = 0;
            while (slot < MaxCombos && combos[slot].button_simulated != GamepadButton::None && combos[slot].button_simulated != simulated)
                slot++;

            if (value[0] == '\0')
            {
                if (slot == MaxCombos || combos[slot].button_simulated == GamepadButton::None)
                    return;

                for (int i = slot; i + 1 < MaxCombos; i++)
                    combos[i] = combos[i + 1];
                combos[MaxCombos - 1] = ControllerComboConfig{};
                return;
            }

            if (slot == MaxCombos)
            {
                LogError("Too many simulate_ combos (Max: %d) - Ignoring %s", MaxCombos, value);
                return;
            }

            ControllerComboConfig combo{};
            combo.button_simulated = simulated;
            if (!ParseHotKey(value, combo.buttons))
            {
                LogError("Invalid simulate_ combo: '%s' (expected one or two buttons joined by '+') - Ignoring it !", value);
                return;
            }

            combos[slot] = combo;
        }

        // Out-of-range values are refused, not wrapped into the field.
        bool ParseIntInRange(const char *name, const char *value, long min, long max, long *out)
        {
            char *end = nullptr;
            const long parsed = strtol(value, &end, 10);
            if (end == value || *end != '\0' || parsed < min || parsed > max)
            {
                LogError("Invalid value for %s: '%s' (expected %ld to %ld) - Ignoring it !", name, value, min, max);
                return false;
            }

            *out = parsed;
            return true;
        }

        bool IsNumber(const std::string &s)
        {
            std::string::const_iterator it = s.begin();
            while (it != s.end() && std::isdigit(*it))
                ++it;
            return !s.empty() && it == s.end();
        }

        void ParseVidPidList(const char *name, const char *value, std::vector<VidPid> *out)
        {
            out->clear();

            char *context;
            char *tok = strtok_r(const_cast<char *>(value), ",", &context);

            while (tok != nullptr)
            {
                if (strchr(tok, '-') == nullptr)
                    LogError("Invalid %s entry: '%s' (expected VID-PID or VID-*) - Ignoring it !", name, tok);
                else
                    out->push_back(VidPid(tok));
                tok = strtok_r(nullptr, ",", &context);
            }
        }

        // source is null for a button: only a stick direction can follow another button.
        void ParseBinding(const char *value, std::array<PinId, MaxPinsPerButton> &button_pin, ControllerAnalogConfig *analogCfg, GamepadButton *source)
        {
            int button_pin_idx = 0;
            char *context;
            char *tok = strtok_r(const_cast<char *>(value), ",", &context);

            // Reset binding when a new one is found
            analogCfg->bind = AnalogAxis::Unknown;
            analogCfg->sign = 0.0;
            for (int i = 0; i < MaxPinsPerButton; i++)
                button_pin[i] = PinId{};
            if (source != nullptr)
                *source = GamepadButton::None;

            while (tok != nullptr)
            {
                if (IsNumber(tok))
                {
                    int pin = atoi(tok);

                    if (button_pin_idx < MaxPinsPerButton)
                    {
                        if (pin >= 0 && pin < static_cast<int>(MaxPinCount))
                            button_pin[button_pin_idx++] = pin;
                        else
                            LogError("Invalid PIN: %d (Max: %d) - Ignoring it !", pin, static_cast<int>(MaxPinCount));
                    }
                    else
                        LogError("Too many button pin configured (Max: %d) (Ignoring pin: %d)", MaxPinsPerButton, pin);
                }
                else if (!ParseAnalogBinding(tok, analogCfg))
                {
                    // Axes are matched first, so X and Y name the axes here, never the buttons.
                    const GamepadButton button = ParseButton(tok);
                    if (source != nullptr && button != GamepadButton::None && !IsStickDirection(button))
                        *source = button;
                    else
                        LogError("Invalid button/axis: %s (Ignoring it) !", tok);
                }

                tok = strtok_r(nullptr, ",", &context);
            }
        }

        constexpr struct
        {
            std::string_view name;
            ControllerType type;
        } ControllerTypeNames[] = {
            {"prowithbattery", ControllerType::ProWithBattery},
            {"tarragon", ControllerType::Tarragon},
            {"snes", ControllerType::Snes},
            {"pokeballplus", ControllerType::PokeballPlus},
            {"gamecube", ControllerType::Gamecube},
            {"pro", ControllerType::Pro},
            {"3rdpartypro", ControllerType::ThirdPartyPro},
            {"n64", ControllerType::N64},
            {"sega", ControllerType::Sega},
            {"nes", ControllerType::Nes},
            {"famicom", ControllerType::Famicom},
        };

        ControllerType ParseControllerType(const char *value)
        {
            std::string type = ToLower(value);

            for (const auto &entry : ControllerTypeNames)
            {
                if (type == entry.name)
                    return entry.type;
            }

            return ControllerType::Unknown;
        }

        // "none" is the explicit way to say no preset, which is what an Ultrahand option can write.
        std::string ParsePreset(const char *value)
        {
            std::string preset = ToLower(value);
            return preset == "none" ? std::string() : preset;
        }

        int ParseGlobalConfigLine(void *data, const char *section_name, const char *name, const char *value)
        {
            IniSection *section = static_cast<IniSection *>(data);
            if (!EqualsIgnoreCase(section->name, section_name))
                return 1;

            section->found = true;
            const std::string nameStr = ToLower(name);

            long number = 0;
            if (nameStr == "polling_thread_priority")
            {
                // The range the NPDM allows (sys-con.json); anything else fails every threadCreate.
                if (ParseIntInRange(name, value, 24, 63, &number))
                    section->global->polling_thread_priority = static_cast<int8_t>(number);
            }
            else if (nameStr == "log_level")
                section->global->log_level = LogLevelFromInt(atoi(value));
            else if (nameStr == "discovery_mode")
            {
                if (ParseIntInRange(name, value, static_cast<long>(DiscoveryMode::HidAndXbox), static_cast<long>(DiscoveryMode::VidPid), &number))
                    section->global->discovery_mode = static_cast<DiscoveryMode>(number);
            }
            else if (nameStr == "auto_add_controller")
                section->global->auto_add_controller = (atoi(value) == 0) ? false : true;
            else if (nameStr == "network_controller")
                section->global->network_controller = (atoi(value) == 0) ? false : true;
            else if (nameStr == "network_controller_port")
            {
                if (ParseIntInRange(name, value, 1, 65535, &number))
                    section->global->network_controller_port = static_cast<uint16_t>(number);
            }
            else if (nameStr == "mode")
            {
                std::string modeStr = ToLower(value);
                if (modeStr == "mitm")
                    section->global->mode = VirtualPadMode::Mitm;
                else if (modeStr == "hiddbg")
                    section->global->mode = VirtualPadMode::Hiddbg;
                else if (modeStr == "disabled")
                    section->global->mode = VirtualPadMode::Disabled;
                else
                    LogError("Unknown mode: %s (expected 'mitm', 'hiddbg' or 'disabled') - Ignoring it !", value);
            }
            else if (nameStr == "preset")
                section->global->preset = ParsePreset(value);
            else if (nameStr == "discovery_vidpid")
                ParseVidPidList(name, value, &section->global->discovery_vidpid);
            else if (nameStr == "discovery_exclude_vidpid")
                ParseVidPidList(name, value, &section->global->discovery_exclude_vidpid);
            else
            {
                LogError("Unknown key: %s, continue anyway ...", name);
            }

            return 1; // Success
        }

        AnalogAxis ParseAnalogAxis(std::string_view name, std::string_view prefix)
        {
            if (!name.starts_with(prefix))
                return AnalogAxis::Unknown;

            const std::string_view axis = name.substr(prefix.size());
            for (const auto &entry : AxisNames)
            {
                if (axis == entry.name)
                    return entry.axis;
            }

            return AnalogAxis::Unknown;
        }

        // Only [global] preset=: the rest of [global] is LoadGlobal's, and logging its errors
        // again on every controller connection would be noise.
        int ParsePresetLine(void *data, const char *section_name, const char *name, const char *value)
        {
            IniSection *section = static_cast<IniSection *>(data);
            if (EqualsIgnoreCase(section->name, section_name) && EqualsIgnoreCase(name, "preset"))
                section->global->preset = ParsePreset(value);
            return 1;
        }

        int ParseControllerConfigLine(void *data, const char *section_name, const char *name, const char *value)
        {
            IniSection *section = static_cast<IniSection *>(data);
            if (!EqualsIgnoreCase(section->name, section_name))
                return 1;

            section->found = true;
            const std::string nameStr = ToLower(name);
            ControllerSettings &settings = *section->controller;
            ControllerConfig &config = settings.controller;

            GamepadButton buttonId = ParseButton(nameStr.c_str());
            if (buttonId != GamepadButton::None)
            {
                config.buttons_analog_used = true;
                GamepadButton *source = IsStickDirection(buttonId) ? &config.stick_source[buttonId] : nullptr;
                ParseBinding(value, config.buttons_pin[buttonId], &config.buttons_analog[buttonId], source);
            }
            else if (nameStr == "driver")
                settings.driver = ToLower(value);
            else if (nameStr == "profile")
                settings.profile = ToLower(value);
            else if (nameStr == "input_max_packet_size")
                config.input_max_packet_size = atoi(value);
            else if (nameStr == "output_max_packet_size")
                config.output_max_packet_size = atoi(value);
            else if (nameStr == "controller_type")
                settings.style.type = ParseControllerType(value);
            else if (nameStr.starts_with("simulate_"))
            {
                GamepadButton btn = ParseButton(nameStr.substr(9).c_str());
                if (btn != GamepadButton::None && btn < GamepadButton::Count)
                    SetCombo(&config, btn, value);
                else
                    LogError("Unknown key: %s, continue anyway ...", nameStr.c_str());
            }
            else if (AnalogAxis deadzoneAxis = ParseAnalogAxis(nameStr, "deadzone_"); deadzoneAxis != AnalogAxis::Unknown)
            {
                // 100 would divide by zero when the deadzone rescales the rest of the range.
                long percent = 0;
                if (ParseIntInRange(name, value, 0, 99, &percent))
                    config.analog_deadzone_percent[deadzoneAxis] = static_cast<uint8_t>(percent);
            }
            else if (AnalogAxis factorAxis = ParseAnalogAxis(nameStr, "factor_"); factorAxis != AnalogAxis::Unknown)
            {
                long percent = 0;
                if (ParseIntInRange(name, value, 0, 255, &percent))
                    config.analog_factor_percent[factorAxis] = static_cast<uint8_t>(percent);
            }
            else if (nameStr == "rumble_strength")
            {
                long percent = 0;
                if (ParseIntInRange(name, value, 0, 400, &percent))
                    config.rumble_strength_percent = static_cast<uint16_t>(percent);
            }
            else if (nameStr == "vibration")
            {
                // Not the previous layer's template: a broken key means this controller has none.
                if (!ParseRumbleTemplate(value, &config.rumble))
                    config.rumble = ControllerRumbleConfig{};
            }
            else if (nameStr == "color_body")
                settings.style.body_color = ParseColor(value);
            else if (nameStr == "color_buttons")
                settings.style.buttons_color = ParseColor(value);
            else if (nameStr == "color_leftgrip")
                settings.style.left_grip_color = ParseColor(value);
            else if (nameStr == "color_rightgrip")
                settings.style.right_grip_color = ParseColor(value);
            else
            {
                LogError("Unknown key: %s, continue anyway ...", name);
            }
            return 1; // Success
        }

        // inih's line reader over an IFile, a chunk at a time: the file is never in memory whole.
        class IniFileReader
        {
        public:
            explicit IniFileReader(IFile &file) : m_file(file) {}

            static char *ReadLine(char *line, int size, void *stream)
            {
                return static_cast<IniFileReader *>(stream)->Next(line, size);
            }

        private:
            char *Next(char *line, int size)
            {
                int length = 0;
                while (length < size - 1)
                {
                    if (m_pos == m_end)
                    {
                        m_end = m_file.Read(m_chunk, sizeof(m_chunk));
                        m_pos = 0;
                        if (m_end == 0)
                            break;
                    }

                    const char ch = m_chunk[m_pos++];
                    line[length++] = ch;
                    if (ch == '\n')
                        break;
                }

                if (length == 0)
                    return nullptr;

                line[length] = '\0';
                return line;
            }

            IFile &m_file;
            char m_chunk[512];
            size_t m_pos = 0;
            size_t m_end = 0;
        };

        /*
            One pass over the file per layer. inih returns the number of the first bad line; that
            line is skipped and everything else applies, so a typo does not take every [vid-pid]
            section and profile down with it.
        */
        bool ParseLayer(IFileManager &files, const std::string &path, ini_handler handler, IniSection *data)
        {
            std::unique_ptr<IFile> file = files.Open(path, OpenMode::Read);
            if (!file)
            {
                LogError("Unable to open configuration file: '%s' !", path.c_str());
                return false;
            }

            IniFileReader reader(*file);
            const int rc = ini_parse_stream(IniFileReader::ReadLine, &reader, handler, data);
            if (rc > 0)
                LogError("Syntax error in config.ini at line %d - the line is ignored", rc);
            return rc >= 0;
        }
    } // namespace

    /*
        The vibration= grammar, documented for users in config.ini:

            template := (byte | repeat | placeholder | ' ')*
            byte     := hexdigit hexdigit
            repeat   := byte '*' decimal        the byte appears <decimal> times in total
            placeholder := 'LL' | 'LLLL' | 'RR' | 'RRRR'   L low frequency motor, R high
                                                           lowercase means little endian
    */
    bool ParseRumbleTemplate(const char *value, ControllerRumbleConfig *rumble)
    {
        ControllerRumbleConfig parsed;
        uint32_t nibble = 0;
        uint32_t hexByteEnd = UINT32_MAX;

        for (const char *cursor = value; *cursor != '\0'; cursor++)
        {
            if (*cursor == ' ')
                continue;

            if (nibble / 2 >= MaxRumblePacketSize)
            {
                LogError("Invalid vibration template: %s (longer than %d bytes)", value, MaxRumblePacketSize);
                return false;
            }

            if (isxdigit(static_cast<unsigned char>(*cursor)))
            {
                const char upper = static_cast<char>(toupper(static_cast<unsigned char>(*cursor)));
                const uint8_t digit = static_cast<uint8_t>((upper <= '9') ? (upper - '0') : (upper - 'A' + 10));

                if ((nibble % 2) == 0)
                    parsed.packet[nibble / 2] = static_cast<uint8_t>(digit << 4);
                else
                    parsed.packet[nibble / 2] |= digit;

                nibble++;

                if ((nibble % 2) == 0)
                    hexByteEnd = nibble;

                continue;
            }

            if (*cursor == '*')
            {
                char *end = nullptr;
                const long repeat = strtol(cursor + 1, &end, 10);

                /* repeat is bounded before it is added to anything: on the console long is
                   64 bit, so the length check below would be done in signed long and a count
                   near LONG_MAX (what strtol saturates to) would overflow it. */
                if (hexByteEnd != nibble || !isdigit(static_cast<unsigned char>(*(cursor + 1))) || repeat < 1 || repeat > MaxRumblePacketSize)
                {
                    LogError("Invalid vibration template: %s ('*' repeats the hex byte before it, 1 to %d times)", value, MaxRumblePacketSize);
                    return false;
                }

                const uint8_t repeated = parsed.packet[(nibble / 2) - 1];

                if (((nibble / 2) + repeat - 1) > MaxRumblePacketSize)
                {
                    LogError("Invalid vibration template: %s (longer than %d bytes)", value, MaxRumblePacketSize);
                    return false;
                }

                for (long i = 1; i < repeat; i++)
                {
                    parsed.packet[nibble / 2] = repeated;
                    nibble += 2;
                }

                cursor = end - 1; // The for loop steps over the character that ended the count.
                continue;
            }

            const char letter = static_cast<char>(toupper(static_cast<unsigned char>(*cursor)));
            if (letter != 'L' && letter != 'R')
            {
                LogError("Invalid vibration template: %s (unexpected character '%c')", value, *cursor);
                return false;
            }

            const char *runStart = cursor;
            while (*cursor == *runStart)
                cursor++;

            const size_t runLength = cursor - runStart;
            cursor--; // The for loop steps over the character that ended the run.

            if ((runLength != 2 && runLength != 4) || (nibble % 2) != 0)
            {
                LogError("Invalid vibration template: %s (a motor takes 2 or 4 letters of one case, on a byte boundary)", value);
                return false;
            }

            if (((nibble + runLength) / 2) > MaxRumblePacketSize)
            {
                LogError("Invalid vibration template: %s (longer than %d bytes)", value, MaxRumblePacketSize);
                return false;
            }

            ControllerRumbleField &field = (letter == 'L') ? parsed.low : parsed.high;
            if (field.size != 0)
            {
                LogError("Invalid vibration template: %s ('%c' appears twice)", value, *runStart);
                return false;
            }

            field.offset = static_cast<uint8_t>(nibble / 2);
            field.size = static_cast<uint8_t>(runLength / 2);
            field.little_endian = islower(static_cast<unsigned char>(*runStart)) != 0;
            nibble += runLength;
        }

        if ((nibble % 2) != 0)
        {
            LogError("Invalid vibration template: %s (odd number of hex digits)", value);
            return false;
        }

        if (parsed.low.size == 0 && parsed.high.size == 0)
        {
            LogError("Invalid vibration template: %s (no L or R placeholder)", value);
            return false;
        }

        parsed.packet_size = static_cast<uint8_t>(nibble / 2);
        *rumble = parsed;

        return true;
    }

    VidPid::VidPid(const std::string &text) : vid(0), pid(0)
    {
        const std::size_t delimiter = text.find('-');
        if (delimiter == std::string::npos)
            return;

        vid = static_cast<uint16_t>(strtol(text.substr(0, delimiter).c_str(), nullptr, 16));
        pid = static_cast<uint16_t>(strtol(text.substr(delimiter + 1).c_str(), nullptr, 16));
    }

    std::string VidPid::ToString() const
    {
        static constexpr char HexDigits[] = "0123456789abcdef";

        std::string out(9, '-');
        for (int nibble = 0; nibble < 4; nibble++)
        {
            out[3 - nibble] = HexDigits[(vid >> (nibble * 4)) & 0xF];
            out[8 - nibble] = HexDigits[(pid >> (nibble * 4)) & 0xF];
        }

        return out;
    }

    ConfigFile::ConfigFile(IFileManager &files, std::string path)
        : m_files(files),
          m_path(std::move(path))
    {
    }

    std::optional<GlobalConfig> ConfigFile::LoadGlobal() const
    {
        LogDebug("Loading global config: '%s' ...", m_path.c_str());

        GlobalConfig config;
        IniSection section("global", &config);
        if (!ParseLayer(m_files, m_path, ParseGlobalConfigLine, &section))
            return std::nullopt;

        return config;
    }

    bool ConfigFile::AppendController(const VidPid &id, const std::string &profile) const
    {
        auto now = std::chrono::system_clock::now();
        auto timeT = std::chrono::system_clock::to_time_t(now);
        struct tm timeinfo;
        gmtime_r(&timeT, &timeinfo);

        // Refuse to conjure a config file out of nothing; auto-add only extends an existing one.
        if (m_files.FileSize(m_path) == 0)
        {
            LogError("Error: Configuration file does not exist: %s", m_path.c_str());
            return false;
        }

        std::unique_ptr<IFile> file = m_files.Open(m_path, OpenMode::Append);
        if (!file)
        {
            LogError("Error: Unable to open configuration file: %s", m_path.c_str());
            return false;
        }

        char stamp[80];
        SYSCON_SNPRINTF(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d UTC",
                        timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
                        timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);

        std::string payload = "\n[" + id.ToString() + "] ; Automatically added on " + stamp + "\n";
        if (!profile.empty())
            payload += "profile=" + profile + "\n";
        else
            payload += "b=1\na=2\nx=3\ny=4\nl=5\nr=6\nzl=7\nzr=8\nminus=9\nplus=10\ncapture=11\nhome=12\n";
        if (file->Write(payload.data(), payload.size()) != payload.size())
        {
            LogError("Error: Failed to write to configuration file: %s", m_path.c_str());
            return false;
        }

        return true;
    }

    bool ConfigFile::LoadLayers(ControllerSettings *settings, uint16_t vendor_id, uint16_t product_id, bool auto_add, const std::string &default_profile) const
    {
        const VidPid id(vendor_id, product_id);
        IniSection defaults("default", settings);
        IniSection controller(id.ToString(), settings);

        LogDebug("Loading controller config: '%s' [default] ...", m_path.c_str());
        if (!ParseLayer(m_files, m_path, ParseControllerConfigLine, &defaults))
            return false;

        LogDebug("Loading controller config: '%s' [%s] ...", m_path.c_str(), id.ToString().c_str());
        if (!ParseLayer(m_files, m_path, ParseControllerConfigLine, &controller))
            return false;

        if (!controller.found && auto_add)
        {
            LogDebug("Controller not found in config file, adding it as '%s'...", default_profile.c_str());
            if (!AppendController(id, default_profile))
                return false;

            LogDebug("Reloading controller config: '%s' [%s] ...", m_path.c_str(), id.ToString().c_str());
            if (!ParseLayer(m_files, m_path, ParseControllerConfigLine, &controller))
                return false;
        }

        if (!settings->profile.empty())
        {
            LogDebug("Loading controller config: '%s' (Profile: [%s]) ... ", m_path.c_str(), settings->profile.c_str());
            IniSection profile(settings->profile, settings);
            if (!ParseLayer(m_files, m_path, ParseControllerConfigLine, &profile))
                return false;

            if (!profile.found)
                LogError("Profile [%s] of [%04x-%04x] is not in config.ini - only [default] and [%04x-%04x] apply", settings->profile.c_str(), vendor_id, product_id, vendor_id, product_id);

            // [VID-PID] again, so it overrides its profile: [default] < [profile] < [VID-PID].
            if (!ParseLayer(m_files, m_path, ParseControllerConfigLine, &controller))
                return false;
        }

        // [global] preset= goes over everything, so one switch changes every controller.
        GlobalConfig global;
        IniSection globalSection("global", &global);
        if (!ParseLayer(m_files, m_path, ParsePresetLine, &globalSection))
            return false;

        if (!global.preset.empty())
        {
            LogDebug("Loading controller config: '%s' (Preset: [%s]) ... ", m_path.c_str(), global.preset.c_str());
            IniSection preset(global.preset, settings);
            if (!ParseLayer(m_files, m_path, ParseControllerConfigLine, &preset))
                return false;

            if (!preset.found)
                LogError("Preset [%s] is not in config.ini - ignoring it", global.preset.c_str());
        }

        return true;
    }

    std::optional<ControllerSettings> ConfigFile::LoadController(uint16_t vendor_id, uint16_t product_id, bool auto_add, const std::string &default_profile) const
    {
        ControllerSettings settings;
        if (!LoadLayers(&settings, vendor_id, product_id, auto_add, default_profile))
            return std::nullopt;

        const ControllerConfig &config = settings.controller;
        if (std::none_of(AllDigitalButtons.begin(), AllDigitalButtons.end(), [&config](GamepadButton button) { return config.buttons_pin[button][0] != 0; }))
            LogError("No buttons configured for this controller [%04x-%04x] - Stick might works but buttons will not work (https://github.com/o0Zz/sys-con/blob/master/doc/Troubleshooting.md)", vendor_id, product_id);
        else
            LogInfo("Controller successfully loaded (B=%d, A=%d, Y=%d, X=%d, ...) !", config.buttons_pin[GamepadButton::B][0].Raw(), config.buttons_pin[GamepadButton::A][0].Raw(), config.buttons_pin[GamepadButton::Y][0].Raw(), config.buttons_pin[GamepadButton::X][0].Raw());

        return settings;
    }

    std::string ConfigFile::FindDriver(uint16_t vendor_id, uint16_t product_id) const
    {
        ControllerSettings settings;
        if (!LoadLayers(&settings, vendor_id, product_id, false, ""))
            LogError("Unable to load the configuration of [%04x-%04x] !", vendor_id, product_id);

        return settings.driver;
    }
} // namespace syscon
