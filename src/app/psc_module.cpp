#include "psc_module.h"
#include "usb_module.h"
#include "config_handler.h"
#include "controller_handler.h"
#include "network_module.h"
#include "logger.h"
#include "Thread.h"

namespace syscon::psc
{
    namespace
    {
        PscPmModule pscModule;
        const uint32_t dependencies[] = {PscPmModuleId_Fs};

        // Must be large enough for controllers::Clear()'s teardown on sleep/shutdown: destructor
        // chains through every connected controller plus several Log*() calls, each driving
        // newlib's stack-heavy vsnprintf internals. 0x1000 was observed to overflow (crash report
        // showed SP sitting exactly at the stack region's floor) - sized to match the USB threads.
        syscon::Thread g_psc_thread{0x4000, 0x2C, -2};

        bool is_psc_thread_running = false;
        bool is_psc_module_open = false;

        void PscThreadFunc()
        {
            const Waiter waiters[] = {waiterForEvent(&pscModule.event), g_psc_thread.StopWaiter()};
            do
            {
                s32 idx = 0;
                const Result rc = waitObjects(&idx, waiters, 2, UINT64_MAX);
                if (R_SUCCEEDED(rc) && idx == 1)
                    break;
                if (R_SUCCEEDED(rc))
                {
                    PscPmState pscState;
                    u32 out_flags;
                    if (R_SUCCEEDED(pscPmModuleGetRequest(&pscModule, &pscState, &out_flags)))
                    {
                        switch (pscState)
                        {
                            case PscPmState_Awake:
                            case PscPmState_ReadyAwaken:
                                ::syscon::logger::LogDebug("Power management: Awake");
                                if (pscState == PscPmState_Awake)
                                    ::syscon::networkpad::RecreatePad();
                                break;
                            case PscPmState_ReadyShutdown:
                            case PscPmState_ReadySleep:
                                ::syscon::logger::LogDebug(pscState == PscPmState_ReadyShutdown ? "Power management: Shutdown" : "Power management: Sleep");
                                controllers::Clear();
                                break;
                            default:
                                break;
                        }
                        pscPmModuleAcknowledge(&pscModule, pscState);

                        // Only after the acknowledge: the main loop closes the module as soon as
                        // this flag drops.
                        if (pscState == PscPmState_ReadyShutdown)
                            is_psc_thread_running = false;
                    }
                }
            } while (is_psc_thread_running);
        }
    } // namespace

    int Initialize()
    {
        Result rc = pscmGetPmModule(&pscModule, PscPmModuleId(0x7E), dependencies, sizeof(dependencies) / sizeof(uint32_t), true);
        if (R_FAILED(rc))
            return rc;

        is_psc_module_open = true;
        is_psc_thread_running = true;
        rc = g_psc_thread.Start(PscThreadFunc);
        if (R_FAILED(rc))
            is_psc_thread_running = false;
        return rc;
    }

    bool IsRunning()
    {
        return is_psc_thread_running;
    }

    void Exit()
    {
        is_psc_thread_running = false;

        g_psc_thread.Stop();

        if (is_psc_module_open)
        {
            pscPmModuleFinalize(&pscModule);
            pscPmModuleClose(&pscModule);
            eventClose(&pscModule.event);
            is_psc_module_open = false;
        }
    }
}; // namespace syscon::psc