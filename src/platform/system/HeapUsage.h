#pragma once
#include <unistd.h>

extern "C" char *fake_heap_start;

namespace syscon
{
    // How far sbrk has moved into the static heap. newlib's mallinfo() reports nonsense on this
    // toolchain; this high-water mark decides INNER_HEAP_SIZE, and one that keeps rising while
    // controllers or games come and go is a leak.
    inline long HeapClaimed()
    {
        return static_cast<long>(static_cast<char *>(sbrk(0)) - fake_heap_start);
    }
} // namespace syscon
