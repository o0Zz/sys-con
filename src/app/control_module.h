#pragma once

#include "config_handler.h"
#include <switch.h>

/*
    The "syscon" service: commands with no input and no output, one per session, as Ultrahand's
    `ipc-exec syscon <id>` and its `module stop` (toolbox.json: shutdown_service/shutdown_cmd)
    send them. The ids are part of the package in src/ultrahand/ and of toolbox.json.
*/
namespace syscon::control
{
    enum class Command : u32
    {
        ReloadConfig = 0,
        ReconnectControllers = 1,
        Exit = 2,
    };

    Result Initialize(const config::GlobalConfig &globalConfig);
    void Exit();

    // Waits up to timeout_ns for a client to ask sys-con to exit.
    bool WaitForExitRequest(s64 timeout_ns);
} // namespace syscon::control
