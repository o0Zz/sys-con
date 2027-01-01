# sys-con architecture

How the sysmodule is put together, and where to look when something breaks.

---

## Where things live

The tree is split by **origin**, not by what kind of code something is:

```
src/         code authored in this repository
external/    code that comes from another repository
```

`external/` holds the two git submodules (`libnx`, `HIDDataInterpreter`) and the vendored copy of `inih`. Note that HIDDataInterpreter is a
sys-con library too — it simply already lives in its own repo, which is precisely why it is
in `external/` rather than `src/`. The directory name is about *where the code lives*, not
about who wrote it.

That rule also describes the one thing likely to change here: `src/controllerlib/` is a
standalone library that has not been extracted yet. The day it is, it moves to `external/`
and becomes a fourth submodule, exactly as HIDDataInterpreter did.

---

## The layers

```
                   ┌─────────────────────────────────────────────┐
      src/app/     │  App · UsbDiscovery · ControllerRegistry    │  program body, discovery
                   │  Config · Log · PowerManager                │  config, logging, sleep/wake
                   │  NetworkPad                                 │  the network pad (opt-in)
                   │  ControlService                             │  the "syscon" service (Ultrahand)
                   └───────────────┬─────────────────────────────┘
                                   │ IController, ILogger, IFileManager
                   ┌───────────────┴─────────────────────────────┐
src/controllerlib/ │  BaseController  +  11 drivers (drivers/)   │  standalone library.
                   │  IUSBDevice · IUSBInterface · IUSBEndpoint  │  No libnx, no sys-con.
                   └───────────────┬─────────────────────────────┘
                                   │ implemented by
                   ┌───────────────┴─────────────────────────────┐
   src/platform/   │  usb/     UsbDevice/Interface/Endpoint      │  usbHs
                   │           UsbHsLock                         │  serialises usbHs calls
                   │  network/ UdpDevice/Interface/Endpoint      │  a socket, shaped like USB
                   │           UdpSocketDriver                   │  bsd:u + nifm, UDP only
                   │  input/   GamepadHandler                    │  polling thread, hiddbg pads
                   │           KeyboardMouseHandler              │  keyboard and mouse
                   │  mitm/    HidMitmServer · sm_mitm           │  the hid MITM (mode=mitm)
                   │           HidSharedMemoryManager            │  motion, rumble, GC triggers
                   │  system/  Runtime · Thread                  │  entry point, threads
                   │           IFileManager · HorizonResult      │  files, Result codes
                   └─────────────────────────────────────────────┘
```

**`src/controllerlib/` is a standalone library, not a layer of sys-con.** It sits under
`src/` only because it has not been extracted to its own repository yet — not because it is
part of the sysmodule. It knows nothing about sys-con, Horizon, libnx or Atmosphere, it
configures and builds entirely on its own
(`cmake -S src/controllerlib -B build-controllerlib`, no flags), and it owns its language
standard, warning set and dependencies. Everything it needs from the outside world arrives
through four pure interfaces (`IUSBDevice`, `IUSBInterface`, `IUSBEndpoint`, `ILogger`),
which `src/platform/` implements.

Sitting next to sys-con's own code makes that easy to erode, so CI builds the library
standalone on every push. Give it a dependency on anything in `src/app/` or `src/platform/`
and that job fails.

Everything the library declares lives in `namespace controllerlib`. sys-con's headers
qualify (`controllerlib::Status`, `controllerlib::IController`); its `.cpp` files open the
namespace with `using namespace controllerlib;` after their includes, so a sys-con header
never re-exports the library into whatever includes it. `src/platform/system/HorizonResult.h` is
where `controllerlib::Status` becomes a Horizon `Result`, and it is the only place the two
error domains meet.

That is the single most important property of this codebase: it is why the drivers can be
unit-tested on a PC with ordinary gtest mocks, with no emulator and no hardware, and why
the library could be lifted into its own repository without touching a line of it. **Do not
introduce a libnx — or a sys-con — dependency into `src/controllerlib/`.** In particular the
root `CMakeLists.txt` must not reach into it with `syscon_*` helpers; it only says where
HIDDataInterpreter lives, calls `add_subdirectory()`, and links the `ControllerLib` target.
See [src/controllerlib/README.md](../src/controllerlib/README.md).

`src/companion/` is a separate homebrew NRO used to eyeball raw stick/rumble values while
debugging. It shares nothing with the sysmodule but the repo.

---

## The input pipeline

One pass of this runs per controller, per poll, on that controller's own thread:

```
 USB endpoint
     │  UsbEndpoint::Read()
     ▼
 BaseController::ReadNextBuffer()        pick an endpoint, drain to the freshest report
     │                                   (round-robin across m_inPipe; "keep latest")
     ▼  raw bytes
 <Driver>::ParseData()                   per-controller: decode the wire format
     │                                   pure virtual — this is what a new driver implements
     ▼  RawInputData        buttons indexed by PHYSICAL PIN, analog by axis
 BaseController::MapRawInputToNormalized()
     │                                   deadzone → factor → pin-to-button mapping →
     │                                   analog-as-digital → combo simulation
     ▼  NormalizedButtonData   buttons indexed by GamepadButton, sticks as floats,
     │                         ZL/ZR travel, motion in SDL's frame (see NormalizedMotion)
 GamepadHandler::UpdateInput()
     │
     ▼
 GamepadHandler::UpdateControllerState()    publish to the console as a virtual pad
```

### The two button index spaces

This trips up nearly everyone, so it is worth stating plainly. There are **two different
arrays of booleans**, both called `buttons`:

| Array | Indexed by | Meaning |
|---|---|---|
| `RawInputData::buttons` (`RawButtonStates`, `MaxPinCount` = 36) | physical pin id (`PinId`) | "button 5 on the wire is pressed" |
| `NormalizedButtonData::buttons` (`GamepadButtonStates`) | `GamepadButton` | "the Switch's `A` is pressed" |

`ControllerConfig::buttons_pin` is the mapping between them, and it is what a user edits in
`config.ini` (`a=2` means "Switch A comes from pin 2"). Pin `0` means *unmapped*.

Two consequences to be careful about:

- Drivers are not consistent about whether pins are 0- or 1-based. Most start writing at
  `buttons[1]`; `GenericHIDController` starts at `buttons[0]`, which collides with the
  "unmapped" sentinel.
- The D-pad occupies pseudo-pins above the HID button range: `DPAD_UP_BUTTON_ID` 32,
  `DPAD_DOWN_BUTTON_ID` 33, `DPAD_LEFT_BUTTON_ID` 34, `DPAD_RIGHT_BUTTON_ID` 35
  (`PinId.h`), separate from `GamepadButton::DpadUp`.

---

## Threads

| Thread | Created in | Priority / core | Does |
|---|---|---|---|
| main | `App.cpp` | — | starts the services, then waits for shutdown or an exit request |
| USB arrival | `UsbDiscovery.cpp` | `0x3A`, any core | waits on USB events, probes interfaces, builds controllers |
| USB removal | `UsbDiscovery.cpp` | `0x2C`, any core | notices unplugs, calls `ControllerRegistry::RemoveUnplugged` |
| per-controller polling | `GamepadHandler::StartThread` | config `polling_thread_priority`, **core 3** | the pipeline above, one thread per controller |
| PSC | `PowerManager.cpp` | `0x2C`, any core | sleep/wake; clears the `ControllerRegistry` |
| control | `ControlService.cpp` | `0x2C`, any core | serves the `syscon` service: reload config (and each gamepad's mapping, handed to its input thread), reconnect controllers (`ControllerRegistry::Clear()`), exit |
| HID MITM | `HidMitmServer.cpp`; `mode=mitm` only | `0x20`, core 3 | serves the MITM'd `hid` IPC |
| MITM shared-memory mirror | `HidSharedMemoryManager::Start` (`HidSharedMemoryManager.cpp`); `mode=mitm` only | `38`, core 3 | mirrors the real hid shared memory into the fake ones at 200 Hz |

Shared state and its lock:

- The live controller set is guarded by `ControllerRegistry`'s mutex. It is touched by the
  USB arrival thread (insert), the removal thread (remove), the PSC and control threads
  (clear); at shutdown the registry's destructor clears it.
- Every worker thread is a `syscon::Thread` (`src/platform/system/Thread.h`): it owns its stack and
  is stopped and joined by its destructor.
- All USB access is serialised by `UsbHsLock`, a RAII guard over one process-wide
  `std::recursive_mutex`, held around each usbHs call and never across a controller start.
- `UsbDiscovery`'s plug mutex keeps a controller start and the removal of unplugged
  controllers apart, so a removal never works from a list taken in the middle of a start.
- Polling threads run on **core 3**, which is the core Horizon reserves for input; this is
  deliberate and affects latency.

**Stack sizes are tight.** Polling threads get 8 KiB, PSC, control, USB and MITM threads 16 KiB.
Config parsing puts inih's ~1.1 KiB line buffer (`INI_MAX_LINE`) on the caller's stack,
and the logger formats through `vsnprintf`.
A stack overflow here presents as a hang or a crash on sleep/wake — see TC10 below.

---

## Configuration

`config.ini` is read from `/config/sys-con/`. Settings are applied in layers, each
overriding the last:

```
[global]      → polling rate, log level, discovery mode
[default]     → baseline mapping for every controller
[profile]     → a named reusable mapping, selected by `profile=`
[VID-PID]     → per-device overrides, e.g. [045e-02dd]
```

`ConfigFile::LoadController()` walks these in order. The file is parsed by `inih`
(vendored at `external/ini/`) through `IFileManager`, never through `fopen` directly — which
is what lets the host test build feed it an in-memory file.

---

## The build

One build, on libnx.

The program lives in `src/app/App.cpp` (device-build only; `src/app/CMakeLists.txt` does
not list it, so `<switch.h>` never reaches the host tests). `RunSysmodule` reads the config
and builds an `App`, which owns every service as a member: `Run()` starts them in order and
they are destroyed in reverse, so each outlives the ones that use it. The services know
nothing of each other; `App` wires them together.
`src/platform/system/Runtime.cpp` owns `__appInit`/`main`, does the SM/FS/heap bring-up
(set:sys and the firmware version, then usbHs and pscm) and hands control to
`RunSysmodule`, which opens hiddbg once it has read the config. It constructs a
`StdFileManager` and passes it as an `IFileManager &`.

`GamepadHandler` publishes every pad through hiddbg HDLS in both modes; in mitm mode it also
claims the pad's npad in the `HidSharedMemoryManager` data plane, which is always compiled. The config
`mode` (`hiddbg`, `mitm` or `disabled`; the shipped config.ini sets `mitm`, a missing or
invalid value gives `hiddbg`) picks one at runtime (`ControllerRegistry`'s constructor). The MITM
installs on `hid` through Atmosphère's `sm` tipc extensions (`sm_mitm.c`, a port of
libstratosphere's `sm_ams.os.horizon.c`), so Atmosphère is required at runtime for it.

The build uses `-fno-asynchronous-unwind-tables -fno-unwind-tables -fdata-sections` and
discards the libraries' `.eh_frame` through a linker script and specs file the Makefile
writes into `build/` (`DISCARD_EHFRAME_LD` / `DISCARD_EHFRAME_SPECS`). The C++ exception
runtime libstdc++ drags in is `--wrap`ped (`CXXWRAPPED` in `src/app/Makefile`) into aborts
defined in `Runtime.cpp`, which also defines `operator new`/`delete` (abort on OOM).
The two symbol lists must match: a wrapped symbol that is referenced but has no `__wrap_`
definition fails the link.

Caveats worth knowing before you touch the MITM path:

- The MITM handler creates each pad through hiddbg first (`BuildHdlsDeviceInfo`, so the
  per-controller `controller_type` and colours apply), then claims the npad the console
  assigned it (`WaitForNewNpad`) so the fake shared memory overrides that very slot.
- `HidSharedMemoryManager::Start` creates two fake shared memories up front — a system and
  an application view (`HidFakeViewCount`) — while the system pool still has room.
- The shared-memory entry list is garbage-collected on every `CreateIfNotExists`, against
  the live pids from `svcGetProcessList`.
- `HidMitmServer` tracks domains itself (`HookConvertToDomain`,
  `ProcessDomainRequest`).

---

## Where to look when something breaks

Condensed from [TestPlan.md](TestPlan.md), which carries the full manual test matrix.

| Symptom | Start here |
|---|---|
| No log file / empty log | `Log.cpp` (`LogFile`, `WriteToFile`), `StdFileManager.h` |
| Controller works but mapping is wrong | `Config.cpp`, then `BaseController::MapRawInputToNormalized` |
| Unknown pad not auto-added to `config.ini` | `Config.cpp` (`ConfigFile::AppendController`), `ini.h` |
| A specific pad misreports buttons/axes | that driver's `ParseData`, then `BaseController` |
| Generic/HID pad not detected | `GenericHIDController.cpp` (report-descriptor parsing) |
| Large reports truncated (e.g. DS4) | `ControllerInputBufferSize`, `GetMaxInputBufferSize()` |
| Pad not detected on plug | `UsbDiscovery.cpp` (`WatchArrivals`, `StartDevice`) |
| Pad stays after unplug / ghost pad | `UsbDiscovery.cpp` (`WatchRemovals`), `ControllerRegistry.cpp` |
| Replug leaves stale state | `ControllerRegistry.cpp`, `Xbox360WirelessController.cpp` |
| Missing `config.ini` doesn't fall back | `Config.cpp`, `ini.h` |
| **Crash or hang on sleep/wake** | `PowerManager.cpp`. Each power transition runs `ControllerRegistry::Clear()` on the PSC thread's stack; teardown chains through every controller plus stack-heavy `Log*()`/`vsnprintf`. A crash here usually means that stack is undersized. |

For crashes, `tools/devtools` pulls the Atmosphère report off the console and symbolises it
against the build's archived `sys-con.elf`:

```sh
python tools/devtools crashes --pull
python tools/devtools symbolize --report debug/crashes/<report>.log
```

---

## Testing

The host build (CMake) compiles `src/controllerlib/` plus `Config`/`Log`/`ini` and
runs them under gtest — no hardware, no emulator:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target SysConTests -j
ctest --test-dir build --output-on-failure
```

What is and is not covered:

- **Covered:** most drivers' `ParseData` (not `GenericHIDController`, `Xbox360Controller` or
  `XboxController`, which have no tests), the normalization pipeline, deadzone/factor,
  config parsing (against the *real shipped* `config.ini`), and the
  INI line reader.
- **Not covered:** `App` and its services (`UsbDiscovery`, `ControllerRegistry`, `PowerManager`, `NetworkPad`, `ControlService`) and all of
  `src/platform/` — they pull in libnx and are only compiled by the device build. Changes
  there can only be verified by building the NSP and testing on hardware.

Test doubles live in `tests/mocks/`: `MockDevice`/`MockUSBInterface`/`MockUSBEndpoint` for
the USB interfaces, `MockLogger`, and `MemoryFileManager` for an in-memory `IFileManager`.

---

## The network controller (UDP)

Turned on with `network_controller=1` in `[global]`, off otherwise. It exists so that input can
be scripted from a PC — see [tools/networkpad.py](../tools/networkpad.py) — without a controller
plugged in, which is the only way to test anything below `src/controllerlib/` automatically.

It is **not** a special case in the pipeline. It is a UDP socket wearing the `IUSBDevice` /
`IUSBInterface` / `IUSBEndpoint` interfaces (`src/platform/network/UdpDevice.h`), feeding an
ordinary `BaseController` subclass (`src/controllerlib/include/controllerlib/drivers/NetworkController.h`) that
decodes a 44-byte packet (`NetworkPadReport`). So it goes through the same
`ReadNextBuffer` → `ParseData` → `MapRawInputToNormalized` → handler path as a real pad,
and `UsbDiscovery`, `ControllerRegistry` and both virtual-pad handlers need to know nothing about it.

Its pin numbers are the identity — bit N of the packet is pin N, and N is a `GamepadButton`
value — because nothing physical dictates them. The shipped `[network]` profile writes that
mapping out in full, and `tests/app/test_network_profile.cpp` checks the profile and the decoder
still agree, against the real `config.ini`.

Three things about it are easy to get wrong:

- **The socket is UDP-only on purpose.** `socketInitializeDefault()` asks bsd for ~2.2 MiB of
  transfer memory and `tmemCreate` takes it from the process heap, which is a few hundred KiB in total
  (`INNER_HEAP_SIZE`) — so it does not merely waste memory, it fails.
  One page per TCP buffer, Nintendo's UDP sizes and `sb_efficiency = 1` bring it to 60 KiB
  (`SocketConfig` in `UdpSocketDriver.cpp`). Do not "fix" a socket problem by enlarging this.
- **The pad opts out of `ControllerRegistry::RemoveUnplugged`** (`DeviceHandler::SetRemovable`).
  That function decides "unplugged" by looking for usbHs interface IDs, which this pad has
  none of, so it would otherwise be destroyed the first time a real device was plugged in.
- **`ControllerRegistry::Clear()` destroys it and nothing re-creates it.** Real controllers
  come back because re-acquiring them raises a USB event (or `UsbDiscovery::Rescan()`); this
  one has no such event, so `App` calls `NetworkPad::Recreate()` explicitly on wake and on a
  reconnect.
