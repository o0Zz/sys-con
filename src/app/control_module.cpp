#include "control_module.h"
#include "controller_handler.h"
#include "network_module.h"
#include "usb_module.h"
#include "logger.h"
#include "HorizonResult.h"
#include <cstring>
#include <vector>

namespace syscon::control
{
    namespace
    {
        constexpr s32 MaxSessions = 2;

        const Result ResultUnknownCommand = MAKERESULT(ModuleSysCon, 20);
        constexpr u32 ControlQueryPointerBufferSize = 3;
        // A MITM registration on hid outlives sys-con, and stopping sys-con while a client holds
        // it aborts sm: in mitm mode sys-con only stops with the console.
        const Result ResultExitRefusedInMitm = MAKERESULT(ModuleSysCon, 21);

        // Runs controllers::Clear(), whose teardown needs the same stack as the PSC thread's.
        alignas(0x1000) u8 g_thread_stack[0x4000];
        Thread g_thread{};
        Handle g_port = INVALID_HANDLE;
        std::vector<Handle> g_handles; // [0]=port, [1+]=sessions
        bool g_stop = false;
        UEvent g_exit_event;
        config::VirtualPadMode g_mode = config::VirtualPadMode::HIDDBG;

        // The request is copied out of TLS right after the receive: a log line is an fs IPC and
        // reuses the same buffer.
        alignas(0x10) u8 g_request[0x100];

        struct Reply
        {
            Result rc = 0;
            u32 data_size = 0;
            u16 data = 0;
        };

        void ReconnectControllers()
        {
            ::syscon::logger::LogInfo("Control: reconnecting every controller ...");
            ::syscon::controllers::Clear();
            ::syscon::networkpad::RecreatePad();
            ::syscon::usb::Rescan();
        }

        void ReloadConfig()
        {
            config::GlobalConfig globalConfig;
            if (config::LoadGlobalConfig(CONFIG_FULLPATH, &globalConfig) != 0)
                return;

            ::syscon::logger::SetLogLevel(globalConfig.log_level);
            ::syscon::controllers::SetPollingParameters(globalConfig.polling_timeout_ms, globalConfig.polling_thread_priority);
            ::syscon::logger::LogInfo("Control: config reloaded (log_level=%d, polling_timeout_ms=%d, polling_thread_priority=%d, preset=%s); button mapping applies now, controller_type and colors on the next connection; mode, discovery_*, auto_add_controller and network_controller at the next start",
                                      static_cast<int>(globalConfig.log_level), globalConfig.polling_timeout_ms, globalConfig.polling_thread_priority,
                                      globalConfig.preset.empty() ? "none" : globalConfig.preset.c_str());
            ::syscon::controllers::ReloadMappings();
        }

        Result Dispatch(u32 command_id, bool *exit_after_reply)
        {
            switch (static_cast<Command>(command_id))
            {
                case Command::ReloadConfig:
                    ReloadConfig();
                    return 0;
                case Command::ReconnectControllers:
                    ReconnectControllers();
                    return 0;
                case Command::Exit:
                    if (g_mode == config::VirtualPadMode::MITM)
                    {
                        ::syscon::logger::LogWarning("Control: exit refused in mitm mode");
                        return ResultExitRefusedInMitm;
                    }
                    ::syscon::logger::LogInfo("Control: exit requested");
                    *exit_after_reply = true;
                    return 0;
            }
            ::syscon::logger::LogWarning("Control: unknown command %u", command_id);
            return ResultUnknownCommand;
        }

        void WriteReply(const Reply &reply)
        {
            void *base = armGetTls();
            HipcRequest req = hipcMakeRequestInline(base,
                                                    .type = CmifCommandType_Invalid,
                                                    .num_data_words = (16 + static_cast<u32>(sizeof(CmifOutHeader)) + reply.data_size + 3) / 4, );
            CmifOutHeader *hdr = static_cast<CmifOutHeader *>(cmifGetAlignedDataStart(req.data_words, base));
            hdr->magic = CMIF_OUT_HEADER_MAGIC;
            hdr->version = 0;
            hdr->result = reply.rc;
            hdr->token = 0;
            std::memcpy(hdr + 1, &reply.data, reply.data_size);
        }

        // libnx's serviceCreate asks every new session for its pointer buffer size; sys-con's
        // commands take no buffers, so it is 0.
        Reply Control(u32 command_id)
        {
            if (command_id == ControlQueryPointerBufferSize)
                return Reply{.rc = 0, .data_size = sizeof(u16), .data = 0};
            ::syscon::logger::LogWarning("Control: unsupported control command %u", command_id);
            return Reply{.rc = ResultUnknownCommand};
        }

        void CloseSessionAt(s32 idx)
        {
            svcCloseHandle(g_handles[idx]);
            g_handles.erase(g_handles.begin() + idx);
        }

        void AcceptSession()
        {
            Handle session;
            const Result rc = svcAcceptSession(&session, g_port);
            if (R_FAILED(rc))
            {
                ::syscon::logger::LogError("Control: svcAcceptSession failed: 0x%X", rc);
                return;
            }
            g_handles.push_back(session);
        }

        // Returns true when the request gets a reply.
        bool ProcessRequest(s32 idx, Reply *reply, bool *exit_after_reply)
        {
            const HipcParsedRequest r = hipcParseRequest(g_request);
            const CmifInHeader *in = static_cast<const CmifInHeader *>(cmifGetAlignedDataStart(r.data.data_words, g_request));
            switch (r.meta.type)
            {
                case CmifCommandType_Close:
                    CloseSessionAt(idx);
                    return false;
                case CmifCommandType_Request:
                case CmifCommandType_RequestWithContext:
                    *reply = Reply{.rc = Dispatch(in->command_id, exit_after_reply)};
                    return true;
                case CmifCommandType_Control:
                case CmifCommandType_ControlWithContext:
                    *reply = Control(in->command_id);
                    return true;
                default:
                    ::syscon::logger::LogWarning("Control: unsupported message type %u, closing the session", r.meta.type);
                    CloseSessionAt(idx);
                    return false;
            }
        }

        void ServerThreadFunc(void *)
        {
            Handle reply_target = INVALID_HANDLE;
            Reply reply;
            bool exit_after_reply = false;

            while (!g_stop)
            {
                if (reply_target != INVALID_HANDLE)
                {
                    WriteReply(reply);
                    s32 unused = 0;
                    const Result rc = svcReplyAndReceive(&unused, nullptr, 0, reply_target, 0);
                    if (R_FAILED(rc) && R_VALUE(rc) != KERNELRESULT(TimedOut))
                        ::syscon::logger::LogWarning("Control: reply failed: 0x%X", rc);
                    reply_target = INVALID_HANDLE;

                    if (exit_after_reply)
                        ueventSignal(&g_exit_event);
                    exit_after_reply = false;
                }

                s32 idx = 0;
                const Result rc = svcReplyAndReceive(&idx, g_handles.data(), static_cast<s32>(g_handles.size()), INVALID_HANDLE, UINT64_MAX);
                std::memcpy(g_request, armGetTls(), sizeof(g_request));

                if (R_FAILED(rc))
                {
                    if (R_VALUE(rc) == KERNELRESULT(Cancelled))
                        break;
                    if (R_VALUE(rc) == KERNELRESULT(ConnectionClosed) && idx >= 1 && static_cast<size_t>(idx) < g_handles.size())
                    {
                        CloseSessionAt(idx);
                        continue;
                    }
                    ::syscon::logger::LogError("Control: svcReplyAndReceive failed: 0x%X", rc);
                    break;
                }

                if (idx == 0)
                {
                    AcceptSession();
                    continue;
                }

                const Handle session = g_handles[idx];
                if (ProcessRequest(idx, &reply, &exit_after_reply))
                    reply_target = session;
            }
        }
    } // namespace

    Result Initialize(const config::GlobalConfig &globalConfig)
    {
        g_mode = globalConfig.mode;
        ueventCreate(&g_exit_event, false);

        Result rc = smRegisterService(&g_port, smEncodeName("syscon"), false, MaxSessions);
        if (R_FAILED(rc))
        {
            g_port = INVALID_HANDLE;
            return rc;
        }
        g_handles.push_back(g_port);

        rc = threadCreate(&g_thread, &ServerThreadFunc, nullptr, g_thread_stack, sizeof(g_thread_stack), 0x2C, -2);
        if (R_FAILED(rc))
        {
            Exit();
            return rc;
        }

        rc = threadStart(&g_thread);
        if (R_FAILED(rc))
        {
            threadClose(&g_thread);
            g_thread = Thread{};
            Exit();
        }
        return rc;
    }

    void Exit()
    {
        g_stop = true;

        if (g_thread.handle != INVALID_HANDLE)
        {
            svcCancelSynchronization(g_thread.handle);
            threadWaitForExit(&g_thread);
            threadClose(&g_thread);
            g_thread = Thread{};
        }

        if (g_port != INVALID_HANDLE)
        {
            for (size_t i = 1; i < g_handles.size(); i++)
                svcCloseHandle(g_handles[i]);
            g_handles.clear();
            svcCloseHandle(g_port);
            smUnregisterService(smEncodeName("syscon"));
            g_port = INVALID_HANDLE;
        }
    }

    bool WaitForExitRequest(s64 timeout_ns)
    {
        return R_SUCCEEDED(waitSingle(waiterForUEvent(&g_exit_event), timeout_ns));
    }
} // namespace syscon::control
