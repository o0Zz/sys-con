#pragma once
#include "controllerlib/Status.h"
#include <cstdint>
#include <cstddef>

namespace controllerlib
{
    class IUSBEndpoint
    {
    public:
        enum class Direction : uint8_t
        {
            In = 0x80,
            Out = 0x00,
        };

        struct EndpointDescriptor
        {
            uint8_t bLength;
            uint8_t bDescriptorType;
            uint8_t bEndpointAddress;
            uint8_t bmAttributes;
            uint16_t wMaxPacketSize;
            uint8_t bInterval;
        };

        virtual ~IUSBEndpoint() = default;

        // Open and close the endpoint. if maxPacketSize is not set, it uses wMaxPacketSize from the descriptor.
        virtual Status Open(int maxPacketSize = 0) = 0;
        virtual void Close() = 0;

        // Timeout leaves the transfer in flight; the next write on the endpoint returns Timeout
        // too until it has finished.
        virtual Status Write(const uint8_t *inBuffer, size_t bufferSize) = 0;
        // For output sent again and again while input is read: returns once the transfer is
        // posted, and Timeout while the previous one is still in flight.
        virtual Status WriteNoWait(const uint8_t *inBuffer, size_t bufferSize) = 0;
        virtual Status Read(uint8_t *outBuffer, size_t *bufferSizeInOut, uint64_t aTimeoutUs) = 0;

        virtual IUSBEndpoint::Direction GetDirection() = 0;
        virtual EndpointDescriptor *GetDescriptor() = 0;
    };
} // namespace controllerlib
