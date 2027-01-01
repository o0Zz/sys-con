#pragma once

#include <algorithm>
#include <initializer_list>
#include <stdint.h>

namespace controllerlib
{
    constexpr int MaxControllerInputs = 4;
    constexpr size_t ControllerInputBufferSize = 256;
    constexpr size_t HidReportBufferSize = 512;

    // What a driver can do beyond reporting buttons and axes. Queried through IController::Support().
    enum class ControllerFeature : uint8_t
    {
        Rumble,
        Motion,
        PlayerLed,
    };

    /*
        One linear resonant actuator: a low and a high frequency band, each with an amplitude in
        [0, 1] and a frequency in Hz. The defaults are the resonant frequencies of a silent
        HD-rumble actuator.
    */
    struct RumbleActuator
    {
        float amp_low = 0.0f;
        float freq_low = 160.0f;
        float amp_high = 0.0f;
        float freq_high = 320.0f;

        bool operator==(const RumbleActuator &) const = default;
    };

    /*
        What a game asked for, one actuator per grip. A driver with two eccentric motors has no
        frequency and no left/right split, so it takes the loudest amplitude of each band: the
        low band drives the heavy motor, the high band the light one.
    */
    struct RumbleValue
    {
        RumbleActuator left;
        RumbleActuator right;

        float LowAmplitude() const { return std::max(left.amp_low, right.amp_low); }
        float HighAmplitude() const { return std::max(left.amp_high, right.amp_high); }
        bool IsActive() const { return LowAmplitude() > 0.0f || HighAmplitude() > 0.0f; }

        RumbleValue Scaled(float factor) const
        {
            RumbleValue scaled = *this;
            for (RumbleActuator *actuator : {&scaled.left, &scaled.right})
            {
                actuator->amp_low = std::min(actuator->amp_low * factor, 1.0f);
                actuator->amp_high = std::min(actuator->amp_high * factor, 1.0f);
            }
            return scaled;
        }

        bool operator==(const RumbleValue &) const = default;
    };
} // namespace controllerlib
