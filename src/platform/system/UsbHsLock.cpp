#include "UsbHsLock.h"

namespace syscon
{
    namespace
    {
        std::recursive_mutex g_mutex;
    } // namespace

    UsbHsLock::UsbHsLock()
        : m_guard(g_mutex)
    {
    }
} // namespace syscon
