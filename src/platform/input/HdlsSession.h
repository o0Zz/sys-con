#pragma once
#include <switch.h>

namespace syscon
{
    /*
        hid:dbg, and on 7.0.0+ the HDLS work buffer every virtual pad is attached through. Both
        are released by the destructor, after every pad is gone. One per process.
    */
    class HdlsSession
    {
    public:
        HdlsSession() = default;
        ~HdlsSession();

        HdlsSession(const HdlsSession &) = delete;
        HdlsSession &operator=(const HdlsSession &) = delete;

        Result Open();
        // Does nothing before 7.0.0, which has no HDLS work buffer.
        Result AttachWorkBuffer();

    private:
        bool m_open = false;
        bool m_buffer_attached = false;
        HiddbgHdlsSessionId m_session_id{};
    };
} // namespace syscon
