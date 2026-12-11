#pragma once
#include <switch.h>

/*
 * HID MITM lifecycle facade, used only when the config `mode` is MITM.
 *
 * Implemented by HidMitmServer (src/platform/libnx/HidMitmServer.cpp).
 *
 * Initialize() also starts the shared HidSharedMemoryManager; Finalize() stops it.
 */
namespace syscon::hid::mitm
{
    Result Initialize();
    void Finalize();
} // namespace syscon::hid::mitm
