#pragma once

#include <cstddef>
#include <cstdint>

namespace controllerlib
{
    // A firmware image the host supplies to a driver that has to upload one (XboxWirelessAdapter).
    class IFirmwareSource
    {
    public:
        virtual ~IFirmwareSource() = default;

        // A short read means the end of the image.
        virtual size_t Read(uint8_t *buffer, size_t size) = 0;

        // Where the image comes from, for the log.
        virtual const char *GetName() const = 0;
    };
} // namespace controllerlib
