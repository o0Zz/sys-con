#include "HdlsSession.h"

namespace syscon
{
    namespace
    {
        // Transfer memory, so page-aligned and page-sized; one page is what libnx allocated itself
        // before hiddbgAttachHdlsWorkBuffer took a caller's buffer.
        alignas(0x1000) u8 g_work_buffer[0x1000];
    } // namespace

    HdlsSession::~HdlsSession()
    {
        if (m_buffer_attached)
            hiddbgReleaseHdlsWorkBuffer(m_session_id);
        if (m_open)
            hiddbgExit();
    }

    Result HdlsSession::Open()
    {
        const Result rc = hiddbgInitialize();
        m_open = R_SUCCEEDED(rc);
        return rc;
    }

    Result HdlsSession::DumpNpadAssignment(HiddbgHdlsNpadAssignment *assignment) const
    {
        return hiddbgDumpHdlsNpadAssignmentState(m_session_id, assignment);
    }

    Result HdlsSession::AttachWorkBuffer()
    {
        if (!hosversionAtLeast(7, 0, 0))
            return 0;

        const Result rc = hiddbgAttachHdlsWorkBuffer(&m_session_id, g_work_buffer, sizeof(g_work_buffer));
        m_buffer_attached = R_SUCCEEDED(rc);
        return rc;
    }
} // namespace syscon
