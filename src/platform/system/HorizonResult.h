#pragma once

#include "controllerlib/Status.h"

#include <switch.h>

namespace syscon
{
    /*
        sys-con's module number for Horizon Result codes.

        Horizon packs a Result as MAKERESULT(module, description), so a ControllerLib Status
        handed to Horizon raw would decode as a module sys-con does not own with a description
        of zero, losing the actual error. Convert through ToHorizonResult() instead.

        The number below is arbitrary. It sits in the range Atmosphere leaves to homebrew
        and is not claimed by libnx or Atmosphere, but nothing enforces that, so treat it as
        "a value we picked" rather than "a value reserved for us".
    */
    constexpr u32 ModuleSysCon = 420;

    /// The single explicit bridge from ControllerLib's error domain into Horizon's.
    /// Everything else should stay in one domain or the other.
    inline Result ToHorizonResult(controllerlib::Status status)
    {
        if (controllerlib::Succeeded(status))
            return 0;

        return MAKERESULT(ModuleSysCon, static_cast<u32>(status));
    }

    // The startup calls sys-con cannot run without. The values are part of crash triage.
    enum class StartupStep : u32
    {
        HiddbgOpen = 1,
        UsbHs = 2,
        Pscm = 3,
        SetSys = 4,
        FirmwareVersion = 5,
        Hid = 6,
        HdlsWorkBuffer = 7,
        HidMitm = 8,
    };

    /*
        Aborts with the step, not the service's own result: the compiler merges every abort
        into a single diagAbortWithResult, so the stack trace alone cannot say which call it was.
    */
    inline void AbortOnFailure(Result rc, StartupStep step)
    {
        if (R_FAILED(rc)) [[unlikely]]
            diagAbortWithResult(MAKERESULT(ModuleSysCon, static_cast<u32>(step)));
    }
} // namespace syscon
