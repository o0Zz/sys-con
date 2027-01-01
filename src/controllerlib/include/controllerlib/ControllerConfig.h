#pragma once
#include "controllerlib/AnalogAxis.h"
#include "controllerlib/GamepadButton.h"
#include "controllerlib/PinId.h"

#include <array>
#include <cstdint>

namespace controllerlib
{
    constexpr int MaxPinsPerButton = 2;

    constexpr int MaxCombos = 16;

    constexpr int MaxRumblePacketSize = 64;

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
        uint32_t input_max_packet_size{0};
        uint32_t output_max_packet_size{0};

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

        // Of what a game asks for, never past a pad's full strength. 0 is off.
        uint16_t rumble_strength_percent{100};

        // Only used by drivers that have no rumble of their own, GenericHIDController above all.
        ControllerRumbleConfig rumble;

        // What a running controller can take over from a reloaded config: the input mapping, not
        // the packet sizes or the rumble template, which the driver set itself up with.
        void CopyMappingFrom(const ControllerConfig &other)
        {
            analog_deadzone_percent = other.analog_deadzone_percent;
            analog_factor_percent = other.analog_factor_percent;
            buttons_pin = other.buttons_pin;
            buttons_analog_used = other.buttons_analog_used;
            buttons_analog = other.buttons_analog;
            stick_source = other.stick_source;
            rumble_strength_percent = other.rumble_strength_percent;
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
