#pragma once

#include "Thread.h"
#include <switch.h>
#include <functional>
#include <vector>

namespace syscon
{
    /*
        The "syscon" service: commands with no input and no output, one per session, as Ultrahand's
        `ipc-exec syscon <id>` and its `module stop` (toolbox.json: shutdown_service/shutdown_cmd)
        send them. The ids are part of the package in src/ultrahand/ and of toolbox.json.
    */
    class ControlService
    {
    public:
        enum class Command : u32
        {
            ReloadConfig = 0,
            ReconnectControllers = 1,
            Exit = 2,
        };

        struct Handlers
        {
            std::function<void()> reload_config;
            std::function<void()> reconnect_controllers;
        };

        // allow_exit=false refuses Command::Exit.
        ControlService(Handlers handlers, bool allow_exit);
        ~ControlService();

        ControlService(const ControlService &) = delete;
        ControlService &operator=(const ControlService &) = delete;

        Result Start();

        // Signalled once Command::Exit has been answered.
        Waiter ExitWaiter() { return waiterForUEvent(&m_exit_event); }

    private:
        struct Reply
        {
            Result rc = 0;
            u32 data_size = 0;
            u16 data = 0;
        };

        static void WriteReply(const Reply &reply);
        static Reply Control(u32 command_id);

        void Run();
        void AcceptSession();
        void CloseSessionAt(s32 idx);
        bool ProcessRequest(s32 idx, Reply *reply, bool *exit_after_reply);
        Result Dispatch(u32 command_id, bool *exit_after_reply);

        Handlers m_handlers;
        const bool m_allow_exit;
        Handle m_port = INVALID_HANDLE;
        std::vector<Handle> m_handles; // [0]=port, [1+]=sessions
        UEvent m_exit_event;

        // The request is copied out of TLS right after the receive: a log line is an fs IPC and
        // reuses the same buffer.
        alignas(0x10) u8 m_request[0x100];

        // Runs the handlers, whose controller teardown needs the same stack as PowerManager's.
        Thread m_thread;
    };
} // namespace syscon
