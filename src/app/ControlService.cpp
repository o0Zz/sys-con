#include "ControlService.h"
#include "HorizonResult.h"
#include "Log.h"
#include <cstring>

namespace syscon
{
    namespace
    {
        constexpr s32 MaxSessions = 2;
        constexpr const char *ServiceName = "syscon";

        const Result ResultUnknownCommand = MAKERESULT(ModuleSysCon, 20);
        constexpr u32 ControlQueryPointerBufferSize = 3;
        // A MITM registration on hid outlives sys-con, and stopping sys-con while a client holds
        // it aborts sm: in mitm mode sys-con only stops with the console.
        const Result ResultExitRefusedInMitm = MAKERESULT(ModuleSysCon, 21);
    } // namespace

    ControlService::ControlService(Handlers handlers, bool allow_exit)
        : m_handlers(std::move(handlers)),
          m_allow_exit(allow_exit),
          m_thread(0x4000, 0x2C, -2)
    {
        ueventCreate(&m_exit_event, false);
    }

    ControlService::~ControlService()
    {
        m_thread.Stop();

        if (m_port == INVALID_HANDLE)
            return;

        for (size_t i = 1; i < m_handles.size(); i++)
            svcCloseHandle(m_handles[i]);
        svcCloseHandle(m_port);
        smUnregisterService(smEncodeName(ServiceName));
    }

    Result ControlService::Start()
    {
        Result rc = smRegisterService(&m_port, smEncodeName(ServiceName), false, MaxSessions);
        if (R_FAILED(rc))
        {
            m_port = INVALID_HANDLE;
            return rc;
        }
        m_handles.push_back(m_port);

        return m_thread.Start([this] { Run(); });
    }

    Result ControlService::Dispatch(u32 command_id, bool *exit_after_reply)
    {
        switch (static_cast<Command>(command_id))
        {
            case Command::ReloadConfig:
                m_handlers.reload_config();
                return 0;
            case Command::ReconnectControllers:
                m_handlers.reconnect_controllers();
                return 0;
            case Command::Exit:
                if (!m_allow_exit)
                {
                    LogWarning("Control: exit refused in mitm mode");
                    return ResultExitRefusedInMitm;
                }
                LogInfo("Control: exit requested");
                *exit_after_reply = true;
                return 0;
        }
        LogWarning("Control: unknown command %u", command_id);
        return ResultUnknownCommand;
    }

    void ControlService::WriteReply(const Reply &reply)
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
    ControlService::Reply ControlService::Control(u32 command_id)
    {
        if (command_id == ControlQueryPointerBufferSize)
            return Reply{.rc = 0, .data_size = sizeof(u16), .data = 0};
        LogWarning("Control: unsupported control command %u", command_id);
        return Reply{.rc = ResultUnknownCommand};
    }

    void ControlService::CloseSessionAt(s32 idx)
    {
        svcCloseHandle(m_handles[idx]);
        m_handles.erase(m_handles.begin() + idx);
    }

    void ControlService::AcceptSession()
    {
        Handle session;
        const Result rc = svcAcceptSession(&session, m_port);
        if (R_FAILED(rc))
        {
            LogError("Control: svcAcceptSession failed: 0x%X", rc);
            return;
        }
        m_handles.push_back(session);
    }

    // Returns true when the request gets a reply.
    bool ControlService::ProcessRequest(s32 idx, Reply *reply, bool *exit_after_reply)
    {
        const HipcParsedRequest r = hipcParseRequest(m_request);
        const CmifInHeader *in = static_cast<const CmifInHeader *>(cmifGetAlignedDataStart(r.data.data_words, m_request));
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
                LogWarning("Control: unsupported message type %u, closing the session", r.meta.type);
                CloseSessionAt(idx);
                return false;
        }
    }

    void ControlService::Run()
    {
        Handle reply_target = INVALID_HANDLE;
        Reply reply;
        bool exit_after_reply = false;

        while (!m_thread.IsStopRequested())
        {
            if (reply_target != INVALID_HANDLE)
            {
                WriteReply(reply);
                s32 unused = 0;
                const Result rc = svcReplyAndReceive(&unused, nullptr, 0, reply_target, 0);
                if (R_FAILED(rc) && R_VALUE(rc) != KERNELRESULT(TimedOut))
                    LogWarning("Control: reply failed: 0x%X", rc);
                reply_target = INVALID_HANDLE;

                if (exit_after_reply)
                    ueventSignal(&m_exit_event);
                exit_after_reply = false;
            }

            s32 idx = 0;
            const Result rc = svcReplyAndReceive(&idx, m_handles.data(), static_cast<s32>(m_handles.size()), INVALID_HANDLE, UINT64_MAX);
            std::memcpy(m_request, armGetTls(), sizeof(m_request));

            if (R_FAILED(rc))
            {
                if (R_VALUE(rc) == KERNELRESULT(Cancelled))
                    break;
                if (R_VALUE(rc) == KERNELRESULT(ConnectionClosed) && idx >= 1 && static_cast<size_t>(idx) < m_handles.size())
                {
                    CloseSessionAt(idx);
                    continue;
                }
                LogError("Control: svcReplyAndReceive failed: 0x%X", rc);
                break;
            }

            if (idx == 0)
            {
                AcceptSession();
                continue;
            }

            const Handle session = m_handles[idx];
            if (ProcessRequest(idx, &reply, &exit_after_reply))
                reply_target = session;
        }
    }
} // namespace syscon
