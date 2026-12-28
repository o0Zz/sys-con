#include "PowerManager.h"
#include "Log.h"

namespace syscon
{
    namespace
    {
        constexpr PscPmModuleId SysConModuleId = PscPmModuleId(0x7E);
        constexpr uint32_t Dependencies[] = {PscPmModuleId_Fs};
    } // namespace

    PowerManager::PowerManager(std::function<void()> on_sleep, std::function<void()> on_wake)
        : m_on_sleep(std::move(on_sleep)),
          m_on_wake(std::move(on_wake)),
          m_thread(0x4000, 0x2C, -2)
    {
        ueventCreate(&m_shutdown_event, false);
    }

    PowerManager::~PowerManager()
    {
        m_thread.Stop();

        if (m_module_open)
        {
            pscPmModuleFinalize(&m_module);
            pscPmModuleClose(&m_module);
            eventClose(&m_module.event);
        }
    }

    Result PowerManager::Start()
    {
        Result rc = pscmGetPmModule(&m_module, SysConModuleId, Dependencies, sizeof(Dependencies) / sizeof(Dependencies[0]), true);
        if (R_FAILED(rc))
            return rc;

        m_module_open = true;
        return m_thread.Start([this] { Run(); });
    }

    void PowerManager::Run()
    {
        const Waiter waiters[] = {waiterForEvent(&m_module.event), m_thread.StopWaiter()};
        while (true)
        {
            s32 idx = 0;
            const Result rc = waitObjects(&idx, waiters, 2, UINT64_MAX);
            if (R_SUCCEEDED(rc) && idx == 1)
                return;
            if (R_FAILED(rc))
                continue;

            PscPmState state;
            u32 flags;
            if (R_FAILED(pscPmModuleGetRequest(&m_module, &state, &flags)))
                continue;

            switch (state)
            {
                case PscPmState_Awake:
                case PscPmState_ReadyAwaken:
                    LogDebug("Power management: Awake");
                    if (state == PscPmState_Awake)
                        m_on_wake();
                    break;
                case PscPmState_ReadyShutdown:
                case PscPmState_ReadySleep:
                    LogDebug(state == PscPmState_ReadyShutdown ? "Power management: Shutdown" : "Power management: Sleep");
                    m_on_sleep();
                    break;
                default:
                    break;
            }
            pscPmModuleAcknowledge(&m_module, state);

            // Only after the acknowledge: the main thread closes the module once this is signalled.
            if (state == PscPmState_ReadyShutdown)
            {
                ueventSignal(&m_shutdown_event);
                return;
            }
        }
    }
} // namespace syscon
