#pragma once

#include "IFileManager.h"

/*
 * The sysmodule program: bring-up helpers and the application body.
 *
 * The entry point (__appInit/__appExit/main) is in src/platform/libnx/LibnxRuntime.cpp: it
 * does the SM/FS/heap bring-up, calls the helpers below, and hands control to RunApp().
 */
namespace syscon
{
    // Called from __appInit, where SM is already up.
    void InitializeModules(); // usbHs, pscm
    void FinalizeModules();

    // The application body: config -> controllers -> mode -> USB -> PSC loop -> teardown.
    // fileManager must outlive the call; the logger and the config borrow it.
    void RunApp(IFileManager &fileManager);
} // namespace syscon
