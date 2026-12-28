#pragma once

#include "controllerlib/EnumArray.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace controllerlib
{
    /*
        The library's normalized gamepad layout, i.e. the output side of input mapping. The
        names follow the Nintendo button layout because that is the superset this library
        normalizes to; a host maps them onto whatever its own output device expects.

        This is deliberately distinct from a physical pin (see PinId): a driver reports pins, a
        host's configuration maps pins onto these, and only these leave the library. Scoping the
        enum also keeps None, X, A, B, Y, L, R, ZL, ZR, Minus, Plus, Home, Capture and Count out
        of the global namespace of every translation unit that includes IController.h.
    */
    enum class GamepadButton : uint8_t
    {
        None = 0,
        X,
        A,
        B,
        Y,
        LeftStickClick,
        LeftStickLeft,
        LeftStickRight,
        LeftStickUp,
        LeftStickDown,
        RightStickClick,
        RightStickLeft,
        RightStickRight,
        RightStickUp,
        RightStickDown,
        L,
        R,
        ZL,
        ZR,
        Minus,
        Plus,
        DpadUp,
        DpadRight,
        DpadDown,
        DpadLeft,
        Capture,
        Home,

        Count
    };

    inline constexpr std::size_t GamepadButtonCount = static_cast<std::size_t>(GamepadButton::Count);

    /*
        The buttons that are mapped straight from a pin, i.e. everything except None and the
        eight stick directions (those are derived from analog axes instead, see
        InputNormalizer/MapRawInputToNormalized).
    */
    inline constexpr std::array<GamepadButton, 18> AllDigitalButtons{
        GamepadButton::X,
        GamepadButton::A,
        GamepadButton::B,
        GamepadButton::Y,
        GamepadButton::LeftStickClick,
        GamepadButton::RightStickClick,
        GamepadButton::L,
        GamepadButton::R,
        GamepadButton::ZL,
        GamepadButton::ZR,
        GamepadButton::Minus,
        GamepadButton::Plus,
        GamepadButton::Capture,
        GamepadButton::Home,
        GamepadButton::DpadUp,
        GamepadButton::DpadDown,
        GamepadButton::DpadRight,
        GamepadButton::DpadLeft,
    };

    inline constexpr std::array<GamepadButton, 8> AllStickDirections{
        GamepadButton::LeftStickLeft,
        GamepadButton::LeftStickRight,
        GamepadButton::LeftStickUp,
        GamepadButton::LeftStickDown,
        GamepadButton::RightStickLeft,
        GamepadButton::RightStickRight,
        GamepadButton::RightStickUp,
        GamepadButton::RightStickDown,
    };

    inline constexpr bool IsStickDirection(GamepadButton button)
    {
        for (GamepadButton direction : AllStickDirections)
            if (direction == button)
                return true;
        return false;
    }

    /// One flag per normalized button.
    using GamepadButtonStates = EnumArray<GamepadButton, bool, GamepadButtonCount>;

    static_assert(GamepadButtonCount == 27, "GamepadButton gained or lost a value; check AllDigitalButtons too");
    static_assert(sizeof(GamepadButtonStates) == 27, "GamepadButtonStates should be exactly one bool per button");
    static_assert(AllDigitalButtons.size() == GamepadButtonCount - 1 - 8,
                  "AllDigitalButtons should cover every button except None and the 8 stick directions");
} // namespace controllerlib
