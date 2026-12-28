#include "Thread.h"
#include <new>

namespace syscon
{
    namespace
    {
        constexpr std::align_val_t StackAlignment{0x1000};
    } // namespace

    void Thread::PageDeleter::operator()(u8 *stack) const
    {
        ::operator delete[](stack, StackAlignment);
    }

    Thread::Thread(size_t stack_size, int priority, int core)
        : m_stack_size(stack_size),
          m_priority(priority),
          m_core(core)
    {
        ueventCreate(&m_stop_event, false);
    }

    Thread::~Thread()
    {
        Stop();
    }

    Result Thread::Start(std::function<void()> body)
    {
        if (!m_stack)
            m_stack.reset(static_cast<u8 *>(::operator new[](m_stack_size, StackAlignment)));

        m_body = std::move(body);
        m_stop_requested = false;
        ueventClear(&m_stop_event);

        Result rc = threadCreate(&m_thread, &Thread::Entry, this, m_stack.get(), m_stack_size, m_priority, m_core);
        if (R_FAILED(rc))
        {
            m_thread = ::Thread{};
            return rc;
        }

        rc = threadStart(&m_thread);
        if (R_FAILED(rc))
        {
            threadClose(&m_thread);
            m_thread = ::Thread{};
        }
        return rc;
    }

    void Thread::Stop()
    {
        if (m_thread.handle == INVALID_HANDLE)
            return;

        m_stop_requested = true;
        ueventSignal(&m_stop_event);
        svcCancelSynchronization(m_thread.handle);
        threadWaitForExit(&m_thread);
        threadClose(&m_thread);
        m_thread = ::Thread{};
    }

    void Thread::Entry(void *self)
    {
        static_cast<Thread *>(self)->m_body();
    }
} // namespace syscon
