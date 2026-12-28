#pragma once

#include <mutex>

namespace syscon
{
    /*
        Held around every usbHs call, process-wide: the usbHs commands fail in odd ways when
        issued in parallel (an interface that never finishes acquiring, for one).
    */
    class UsbHsLock
    {
    public:
        UsbHsLock();

    private:
        std::lock_guard<std::recursive_mutex> m_guard;
    };
} // namespace syscon
