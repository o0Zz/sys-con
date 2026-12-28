#pragma once

#include <cstdint>

namespace syscon
{
    // The Switch pad a controller is presented as; config.ini's controller_type.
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

    // What hid shows of the pad: its type and its colours, each 0xRRGGBBAA.
    struct PadStyle
    {
        ControllerType type{ControllerType::Pro};
        uint32_t body_color{0x000000FF};
        uint32_t buttons_color{0x000000FF};
        uint32_t left_grip_color{0x000000FF};
        uint32_t right_grip_color{0x000000FF};
    };
} // namespace syscon
