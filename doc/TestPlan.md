# Introduction

This document provides a minimal test plan to validate sys-con before any release.
It covers the main happy-path scenarios to guarantee a minimally working version,
and it re-exercises past regressions to make sure they have not resurfaced.

**Scope:** manual validation on real hardware (Nintendo Switch) before tagging a release.
The cases that need nobody at the console (TC1, TC3, TC11–TC14, TC23–TC25) also run
unattended: `python -m pytest tests/hardware --switch -v --usb-pad <vid-pid>` (see
[tests/hardware/conftest.py](../tests/hardware/conftest.py) for the rig it expects).

**Pre-requisites:**
- A Nintendo Switch running a compatible CFW (Atmosphère) with the sys-con build under test installed.
- SD card access (directly or through a file manager such as vgedit) to read/edit
  `/config/sys-con/config.ini` and `/config/sys-con/log.txt`.
- The set of controllers listed in the test cases below.

**Conventions:**
- Config file: `/config/sys-con/config.ini`
- Log file: `/config/sys-con/log.txt`
- Unless stated otherwise, start each test case from a clean boot with the default config.
- Each test case ends with a **If this test fails, investigate:** pointer telling a
  developer which source file(s) most likely hold the defect.

---

# Test plan

## TC1: Log file is auto-created

**Steps:**
1. Power off the Switch.
2. On the SD card, delete `/config/sys-con/log.txt`.
3. Boot the Switch.
4. Inspect `/config/sys-con/`.

**Expected result:**
`/config/sys-con/log.txt` is recreated automatically at boot with at least the
startup entries, at the default log level (Info).

**If this test fails, investigate:**
[Log.cpp](../src/app/Log.cpp) (`LogFile` / `WriteToFile` —
directory creation and file open) and the file-manager backend
[StdFileManager.h](../src/platform/system/StdFileManager.h).

---

## TC2: Auto-add of an unknown controller

**Steps:**
1. Ensure `auto_add_controller=1` in the `[global]` section of `config.ini`.
2. Use a controller whose VID-PID has no `[vid-pid]` section in `config.ini`.
3. Boot the Switch and plug the controller.
4. Unplug the controller and open `config.ini`.

**Expected result:**
- The controller is usable immediately after plugging.
- A new `[vid-pid]` section for the controller is appended to `config.ini`.
- No crash, and the existing config content is preserved (not corrupted/truncated).

**If this test fails, investigate:**
[Config.cpp](../src/app/Config.cpp) (auto-add path and
the `.ini` write-back) and [ini.h](../external/ini/ini.h).

---

## TC3: Xbox 360 wired controller

**Steps:**
1. Boot the Switch.
2. Plug an Xbox 360 wired controller (e.g. VID/PID `045e-028e`).
3. Open the input test menu (Settings → Controllers & Sensors → Test Input Devices).
4. Press every button and move both sticks / triggers.

**Expected result:**
Controller connects, all buttons/sticks/triggers map correctly per the `[xbox360]` profile,
no crash.

**If this test fails, investigate:**
[Xbox360Controller.cpp](../src/controllerlib/src/drivers/Xbox360Controller.cpp).

---

## TC4: Generic HID controller

**Steps:**
1. Boot the Switch.
2. Plug a generic HID gamepad.
3. Open the input test menu and exercise all inputs.

**Expected result:**
Controller is detected as a generic HID device, dpad and sticks work, buttons are
reported. No crash.

**If this test fails, investigate:**
[GenericHIDController.cpp](../src/controllerlib/src/drivers/GenericHIDController.cpp)
(HID report-descriptor parsing) and the shared
[BaseController.cpp](../src/controllerlib/src/drivers/BaseController.cpp).

---

## TC5: Xbox 360 wireless — Plug

**Steps:**
1. Boot the Switch.
2. Plug the Xbox 360 wireless receiver (e.g. `045e-0719`).
3. Power on / sync a wireless pad to the receiver.
4. Exercise the inputs in the input test menu.

**Expected result:**
The paired pad appears as a connected controller and all inputs work. No crash.

**If this test fails, investigate:**
[Xbox360WirelessController.cpp](../src/controllerlib/src/drivers/Xbox360WirelessController.cpp)
and the device-attach path in [UsbDiscovery.cpp](../src/app/UsbDiscovery.cpp).

---

## TC6: Xbox 360 wireless — Unplug

**Steps:**
1. Continue from TC5 with a working wireless pad.
2. Power off the wireless pad (or unplug the receiver).

**Expected result:**
The controller disconnects cleanly; log shows the disconnect; the system remains stable.

**If this test fails, investigate:**
The disconnect/teardown path in [UsbDiscovery.cpp](../src/app/UsbDiscovery.cpp)
and [ControllerRegistry.cpp](../src/app/ControllerRegistry.cpp).

---

## TC7: Xbox 360 wireless — Replug

**Steps:**
1. Continue from TC6.
2. Power the pad back on / replug the receiver.
3. Exercise the inputs again.

**Expected result:**
The controller reconnects and works exactly as in TC5. No crash, no duplicate entries.

**If this test fails, investigate:**
[ControllerRegistry.cpp](../src/app/ControllerRegistry.cpp) (stale state
not released on TC6) and
[Xbox360WirelessController.cpp](../src/controllerlib/src/drivers/Xbox360WirelessController.cpp).

---

## TC8: PS4 controller (largest HID report)

**Steps:**
1. Boot the Switch.
2. Plug a DualShock 4 controller (e.g. `054c-09cc`).
3. Exercise all inputs.

**Expected result:**
Controller connects and all inputs work per the `[dualshock4]` profile. No crash,
no truncated/garbled input.

**If this test fails, investigate:**
Report/buffer sizing in
[GenericHIDController.cpp](../src/controllerlib/src/drivers/GenericHIDController.cpp)
and [ControllerConfig.h](../src/controllerlib/include/controllerlib/ControllerConfig.h) (undersized input
buffer would truncate the large DS4 report).

---

## TC9: Missing config.ini does not crash

**Steps:**
1. Power off the Switch.
2. Delete `/config/sys-con/config.ini`.
3. Boot the Switch.
4. Plug a known controller.

**Expected result:**
- sys-con boots without crashing.
- `config.ini` is **not** regenerated (auto-add refuses to create the file).
- The log shows `Unable to open configuration file: '/config/sys-con/config.ini' !`.
- `mode` stays `hiddbg` and no network pad is created.
- A plugged controller is attached with an empty, unmapped config (generic HID driver, no
  buttons or sticks bound), so it shows up but does not respond to input.

**If this test fails, investigate:**
[Config.cpp](../src/app/Config.cpp) (missing-file
handling / fallback to defaults) and [ini.h](../external/ini/ini.h).

---

## TC10: Make sure switch sleep/shutdown works

**Steps:**
1. Plug a controller that produces two config entries / two interfaces (to maximise the
   teardown work done on the psc thread).
2. Boot the Switch.
3. Put the Switch to **sleep** (press the power button briefly), then wake it. Repeat a few times.
4. **Restart** the Switch with the controller still connected.
5. **Shut down** the Switch with the controller still connected.

**Expected result:**
Sleep/wake, reboot and shutdown all complete cleanly with the controller(s) connected.
No crash, and on wake the controller keeps working.

**If this test fails, investigate:**
[PowerManager.cpp](../src/app/PowerManager.cpp). On each power transition the
PSC thread runs `ControllerRegistry::Clear()` on its own stack; the teardown chains
through every connected controller plus stack-heavy `Log*()`/`vsnprintf` calls.
A crash here means that stack is likely undersized.

---

## TC11: mode=disabled

**Steps:**
1. Set `mode=disabled` in the `[global]` section of `config.ini`.
2. Boot the Switch and plug a known controller.

**Expected result:**
- The log shows the `SYS-CON started ...` line, then `sys-con is disabled (mode=disabled) - exiting`,
  and nothing after it.
- No virtual pad appears; the console is otherwise unaffected.

**If this test fails, investigate:**
[App.cpp](../src/app/App.cpp) (`RunSysmodule`, the `VirtualPadMode::Disabled` early return) and
[Config.cpp](../src/app/Config.cpp) (`mode` parsing).

---

## TC12: Network pad

**Steps:**
1. Set `network_controller=1` in the `[global]` section of `config.ini`, keeping the shipped
   `[network]` profile and `[ffff-0001]` section.
2. Boot the Switch and, from a PC on the same network, run
   `python tools/networkpad.py --host <switch-ip> tap A`, then
   `python tools/networkpad.py --host <switch-ip> --hold 1 stick left 0 1`.
3. Remove the `[network]` profile from `config.ini` and reboot.

**Expected result:**
- Step 2: the pad appears on the first packet, the A press and the stick movement are seen
  in the input test menu.
- Step 3: the log shows `NetworkPad: config.ini has no [network] profile - network controller disabled`
  and no network pad is created. No crash.

**If this test fails, investigate:**
[NetworkPad.cpp](../src/app/NetworkPad.cpp) (`AddPad`),
[UdpDevice.cpp](../src/platform/network/UdpDevice.cpp) and
[NetworkController.cpp](../src/controllerlib/src/drivers/NetworkController.cpp).

---

## TC13: mode=mitm smoke test

**Steps:**
1. Set `mode=mitm` in the `[global]` section of `config.ini` and reboot (do not just restart
   sys-con: a stale `hid` MITM registration is only released by a reboot).
2. Plug a known controller, then start any game so the profile-select applet opens.
3. Move the selection with the controller.

**Expected result:**
The selection in the profile-select applet follows the controller (the applets talk to the
real hid). Once the game starts, the log shows it intercepted
(`HidMitm: CreateAppletResource hooked for program 0x0100...`), the game reacts to the
controller, and the console stays stable.

**If this test fails, investigate:**
[GamepadHandler.cpp](../src/platform/input/GamepadHandler.cpp),
[HidSharedMemoryManager.cpp](../src/platform/mitm/HidSharedMemoryManager.cpp) and the MITM server
[HidMitmServer.cpp](../src/platform/mitm/HidMitmServer.cpp).

---

## TC14: Player LEDs follow the player number

**Steps:**
1. Boot the Switch and plug an Xbox 360 wired controller, then the Xbox 360 wireless receiver
   with a synced pad (or use the network pad as the second player).
2. Open the grip/order screen (Controllers → Change Grip/Order) and swap the players.

3. Repeat with each of the other drivers that drive player LEDs: a Dualshock 3, a Pro
   Controller over USB (or another pad on the `switch` driver), an SInput pad that announces
   player LEDs and a Switch 2 Pro Controller. Use them as player 5 once, too.

**Expected result:**
- About a second after each attach, the log shows `Input 0 shows player N` and the pad's LEDs
  show N:
  - Xbox 360: the quadrant (top-left for player 1, top-right for 2, ...).
  - Dualshock 3: LED N for players 1-4, then the PS3's sums (5 is LEDs 4+1, 6 is 4+2, 7 is
    4+3, 8 is 4+3+1).
  - Pro Controller and Switch 2 Pro: the Switch's own patterns (1, 1-2, 1-2-3, all four, then
    1+4, 1+3, 1+3+4, 2+3 for players 5-8).
  - SInput: whatever the pad shows for player N.
- After the swap, each LED moves to its new player number.

**If this test fails, investigate:**
`UpdatePlayerLeds` in [GamepadHandler.cpp](../src/platform/input/GamepadHandler.cpp),
[HdlsSession.cpp](../src/platform/input/HdlsSession.cpp) (`DumpNpadAssignment`) and `SetPlayerLed`
in the pad's driver under [drivers](../src/controllerlib/src/drivers).

---

## TC15: rumble_strength

**Steps:**
1. `mode=mitm`, reboot, plug a controller with rumble, launch the companion NRO
   (`/switch/sys-con.nro`) from hbmenu through the Album.
2. Raise the vibration with `+` to 100 %, once with `rumble_strength=100` in `[default]`, then
   with `0`, `50` and `200` (reboot between values).
3. Set `rumble_strength=500` and reboot.

**Expected result:**
- 0 gives no rumble, 50 a clearly weaker one, 200 a stronger one than 100.
- 500 is refused with an error in the log and the controller keeps 100.

**If this test fails, investigate:**
`rumble_strength` in [Config.cpp](../src/app/Config.cpp), `RumbleValue::Scaled` in
[ControllerTypes.h](../src/controllerlib/include/controllerlib/ControllerTypes.h) and `UpdateOutput`
in [GamepadHandler.cpp](../src/platform/input/GamepadHandler.cpp).

---

## TC16: A rumble the game stops updating ends (#145)

**Steps:**
1. `mode=mitm`, reboot, companion NRO as in TC15, vibration raised to 100 %.
2. Press HOME while it rumbles, and stay on the Home Menu.
3. Go back to the NRO, then close it from the Home Menu while it rumbles.

**Expected result:**
The pad stops rumbling within about 2 seconds in both cases and starts again when the NRO
sends vibration again.

**If this test fails, investigate:**
`GetRumble` and `VibrationTimeoutNs` in
[HidSharedMemoryManager.cpp](../src/platform/mitm/HidSharedMemoryManager.cpp).

---

## TC17: A game that changes the hold type does not loop on the controller applet (#145)

**Steps:**
1. `mode=mitm`, reboot, plug a controller.
2. Start Hades II (or another game that asks for a Joy-Con hold type) and get past the
   controller applet.

**Expected result:**
The applet closes once a controller is confirmed and the game starts; it does not reopen in a
loop.

**If this test fails, investigate:**
The mirrored range (`AfterNpadOffset` to the end of the shared memory) in
[HidSharedMemoryManager.cpp](../src/platform/mitm/HidSharedMemoryManager.cpp): hid keeps the
debug mouse lifo at 0x3DC00 and the npad condition with the hold type at 0x3E200.

---

## TC18: A slow controller does not stall the others (#145)

**Steps:**
1. Boot the Switch and plug a controller, keep moving its stick in the input test menu.
2. Plug an Xbox One controller (its first command can take tens of seconds to complete), then
   a second ordinary controller.

**Expected result:**
- The first controller never stops responding, neither while the Xbox One pad starts nor
  while the second controller starts.
- The log shows at most one `Write not finished after 1000 ms, left pending` per stuck
  endpoint, no storm of them.

**If this test fails, investigate:**
`Write`/`FinishWrite` in [UsbEndpoint.cpp](../src/platform/usb/UsbEndpoint.cpp) and the plug
mutex in [UsbDiscovery.cpp](../src/app/UsbDiscovery.cpp) (the USB lock must not be held
across a controller start).

---

## TC19: Unplugging one controller among many interfaces (#145)

**Steps:**
1. Plug controllers that hold more than 8 USB interfaces together (for example an Xbox
   wireless adapter, a Steam controller and two HID pads).
2. Unplug one of them.

**Expected result:**
Only the unplugged controller disconnects; the others keep working.

**If this test fails, investigate:**
`WatchRemovals` in [UsbDiscovery.cpp](../src/app/UsbDiscovery.cpp) (`MaxAcquiredInterfaces`).

---

## TC20: Plug and unplug a device with interfaces sys-con leaves alone (#145)

**Steps:**
1. Plug and unplug, three times, a controller whose driver opens only some of its interfaces
   (Switch 2 Pro Controller: audio; Steam controller: keyboard and mouse).

**Expected result:**
No crash and no error on unplug; the controller works after each replug.

**If this test fails, investigate:**
`Close` in [UsbInterface.cpp](../src/platform/usb/UsbInterface.cpp) (an interface that was
never acquired must not be closed).

---

## TC21: Switch 2 Pro Controller (#145)

**Steps:**
1. Boot the Switch with the default config and plug a Switch 2 Pro Controller (`057e-2069`).
2. Exercise every button and both sticks in the input test menu; hold the sticks at rest.
3. Recalibrate the sticks on a Switch 2, then plug the controller again.
4. `mode=mitm`, reboot, companion NRO: rumble and six-axis. Turn the pad a quarter turn and
   compare with a Pro Controller in a motion-aim game.
5. Unplug it and use it on its Switch 2 again.
6. Add `057e-2069` to `discovery_exclude_vidpid` and reboot; then remove it, set
   `discovery_mode=1` with `discovery_vidpid=057e-*` and reboot.

**Expected result:**
- The log shows the controller acquired, `N/10 start commands acknowledged` and its stick
  calibration; all buttons map per `[switch2pro]`, the sticks read exactly 0 at rest.
- Step 3 logs `user calibration read` for the left stick (and the right one, which confirms
  its address, 0x1FC080).
- Rumble is felt, six-axis moves in the NRO, and a quarter turn aims as far as with a Pro
  Controller (a shorter aim means the motion time base is off).
- The LED shows the player number.
- The controller is still paired with its Switch 2.
- Step 6: excluded, it is left alone; with `057e-*` listed it is taken.

**If this test fails, investigate:**
[Switch2ProController.cpp](../src/controllerlib/src/drivers/Switch2ProController.cpp)
(`MotionSamplePeriodS` for the aim, the user calibration blocks) and `SelectSwitch2Pro` /
`StartSwitch2Pro` in [UsbDiscovery.cpp](../src/app/UsbDiscovery.cpp).

---

## TC23: Network pad connected and disconnected 100 times

**Steps:**
1. `log_level=1`, `network_controller=1` with the `[network]` profile; boot in `mode=hiddbg`.
2. Connect and disconnect the network pad 100 times, about one second per cycle.
3. Repeat in `mode=mitm` after a reboot.

**Expected result:**
Each connect logs `Created the device for input: 0` and each disconnect
`Released the hiddbg device of input: 0 (Error: 0x00000000)`. In mitm the console gives the
pad the same player every time. The heap logged on the release stops growing after the first
ten cycles (less than 4 KiB between the 10th and the 100th). No error in the log.

**If this test fails, investigate:**
[GamepadHandler.cpp](../src/platform/input/GamepadHandler.cpp) (`ReleaseController`),
[HdlsSession.cpp](../src/platform/input/HdlsSession.cpp) and
[ControllerRegistry.cpp](../src/app/ControllerRegistry.cpp) (`RemoveUnplugged`).

---

## TC24: A game launched and closed 10 times (#143)

**Steps:**
1. `mode=mitm`, `log_level=1`, reboot.
2. Launch the first game of the Home Menu with the first profile, press A once in it, then
   close it from the Home Menu. Repeat 10 times.

**Expected result:**
Every launch logs `HidMitm: CreateAppletResource hooked for program 0x01...` and the game
reacts to the pad; every close logs `Process id ... is not running anymore, remove it !`.
The next launch never gets a black screen. `Heap after a client left` stops growing. No error.

**If this test fails, investigate:**
[HidMitmServer.cpp](../src/platform/mitm/HidMitmServer.cpp) (handles of a request it copied)
and `RunGarbageCollector` in
[HidSharedMemoryManager.cpp](../src/platform/mitm/HidSharedMemoryManager.cpp).

---

## TC25: hbmenu opened through the Album 10 times

**Steps:**
1. `mode=mitm`, `log_level=1`, reboot.
2. Open the Album (hbmenu), wait for it, close it with HOME. Repeat 10 times.

**Expected result:**
Every opening logs `HidMitm: session accepted for program 0x010000000000100D` and every
close reaps the Album. hbmenu comes back with the same process id each time and still reacts
to the pad. No error.

**If this test fails, investigate:**
[HidSharedMemoryManager.cpp](../src/platform/mitm/HidSharedMemoryManager.cpp) (an entry
reused for a new real view of the same process).
