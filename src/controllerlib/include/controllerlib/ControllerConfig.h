#pragma once
#include "controllerlib/AnalogAxis.h"
#include "controllerlib/GamepadButton.h"
#include "controllerlib/PinId.h"

#include <array>
#include <cstdint>
#include <string>

namespace controllerlib
{
    constexpr int MaxPinsPerButton = 2;

    constexpr int MaxCombos = 16;

    constexpr int MaxRumblePacketSize = 64;

    union RGBAColor
    {
        struct
        {
            uint8_t r;
            uint8_t g;
            uint8_t b;
            uint8_t a;
        };
        uint8_t values[4];
        uint32_t rgba_value;
    };

    enum class ControllerType
    {
        Unknown = 0,
        Pro,
        ProWithBattery,
        Tarragon,
        Snes,
        PokeballPlus,
        Gamecube,
        ThirdPartyPro,
        N64,
        Sega,
        Nes,
        Famicom,
        // Never read from the config: a pad becomes one when re-attached with Left/Right held, then L+R or ZL+ZR.
        JoyLeft,
        JoyRight
    };

    inline bool IsJoyCon(ControllerType type)
    {
        return type == ControllerType::JoyLeft || type == ControllerType::JoyRight;
    }

    struct ControllerAnalogConfig
    {
        float sign{1.0};
        AnalogAxis bind{AnalogAxis::Unknown};
    };

    // One motor's slot inside ControllerRumbleConfig::packet. size 0 means the report has no
    // field for that motor.
    struct ControllerRumbleField
    {
        uint8_t offset{0};
        uint8_t size{0};
        bool little_endian{false};
    };

    struct ControllerRumbleConfig
    {
        std::array<uint8_t, MaxRumblePacketSize> packet{};
        uint8_t packet_size{0};
        ControllerRumbleField low;
        ControllerRumbleField high;

        bool IsValid() const { return packet_size > 0; }
    };

    struct ControllerComboConfig
    {
        GamepadButton button_simulated{GamepadButton::None};
        GamepadButton buttons[2]{GamepadButton::None, GamepadButton::None};
    };

    class ControllerConfig
    {
    public:
        std::string driver;
        std::string profile;

        uint32_t input_max_packet_size{0};
        uint32_t output_max_packet_size{0};

        ControllerType controller_type{ControllerType::Pro};
        // EnumArray, so these can only be indexed with an AnalogAxis, and the braced value
        // initializes every element (a plain array would set only element 0).
        AnalogPercentages analog_deadzone_percent{0};
        AnalogPercentages analog_factor_percent{100};

        // Each button can be driven by up to MaxPinsPerButton pins; 0 means unmapped.
        EnumArray<GamepadButton, std::array<PinId, MaxPinsPerButton>, GamepadButtonCount> buttons_pin{};

        bool buttons_analog_used{false};
        EnumArray<GamepadButton, ControllerAnalogConfig, GamepadButtonCount> buttons_analog{};

        // A stick direction bound to a button (rstick_up=ZR) follows that button's trigger travel,
        // or deflects fully while a pin-bound button is held; the button then sends no press.
        EnumArray<GamepadButton, GamepadButton, GamepadButtonCount> stick_source{};

        ControllerComboConfig simulate_combos[MaxCombos];

        // Only used by drivers that have no rumble of their own, GenericHIDController above all.
        ControllerRumbleConfig rumble;

        RGBAColor body_color{0, 0, 0, 255};
        RGBAColor buttons_color{0, 0, 0, 255};
        RGBAColor left_grip_color{0, 0, 0, 255};
        RGBAColor right_grip_color{0, 0, 0, 255};

        // What a running controller can take over from a reloaded config: the input mapping, not
        // the driver, the pad's type or colours, which are fixed when the pad is attached.
        void CopyMappingFrom(const ControllerConfig &other)
        {
            analog_deadzone_percent = other.analog_deadzone_percent;
            analog_factor_percent = other.analog_factor_percent;
            buttons_pin = other.buttons_pin;
            buttons_analog_used = other.buttons_analog_used;
            buttons_analog = other.buttons_analog;
            stick_source = other.stick_source;
            for (int i = 0; i < MaxCombos; i++)
                simulate_combos[i] = other.simulate_combos[i];
        }

        ControllerConfig()
        {
            for (int i = 0; i < MaxCombos; i++)
            {
                simulate_combos[i].button_simulated = GamepadButton::None;
                for (int j = 0; j < 2; j++)
                    simulate_combos[i].buttons[j] = GamepadButton::None;
            }
        }
    };
} // namespace controllerlib
