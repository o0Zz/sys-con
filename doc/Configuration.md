# Configuration

sys-con comes with a configuration folder located in `/config/sys-con/`. It contains configuration for controllers (Button mappings, sticks configuration, triggers configuration, deadzones...). The default file, with every option documented, is [`config.ini`](../config.ini) at the root of this repository.

The configuration is loaded in the following way:
- The `[global]` section is only loaded once, when the switch boots, so if you want to apply a setting, you have to reboot the switch.
- Other sections are for controller configuration, they are loaded each time you plug a controller, so if you want to apply a setting you will have to unplug and then replug your controller to apply it.

When a new controller is plugged, the configuration is loaded in below order
1. First it loads the `[default]` section
2. Then it will load the `[VID-PID]` section
3. If `[VID-PID]` contains a `[profile]`, it will load the `[profile]` then load `[VID-PID]`.

In other words, the loading order is: `[Default]` `[Profile]` `[VID-PID]`.
If you want to override a setting for only 1 controller, it's advised to change the configuration in `[VID-PID]` in order to not impact other controllers

## Mode
The `mode=` key of the `[global]` section selects how controllers are published to the console:
- `hiddbg`: virtual controllers are attached through hiddbg (HDLS).
- `mitm` (set in the shipped `config.ini`): the pads are the same hiddbg devices as in `hiddbg` mode, and sys-con additionally intercepts the `hid` service of the running game, of homebrew launched from the Album and of homebrew installed as an application (forwarders, launchers such as Sphaira), to deliver rumble and motion to them. The Home Menu, system applets and overlays talk to the real `hid` directly.
- `disabled`: sys-con starts, writes its log, then exits without creating any controller.

A `config.ini` without a `mode=` key, with an unknown value, or missing altogether falls back to `hiddbg`.

## Logs
In case of issue, you can look at the logs in `/config/sys-con/log.txt` (On your SDCard).
The logs are automatically created with a log level equal to Info.
For more verbose logs, edit `/config/sys-con/config.ini` and set:

```
[global]
log_level=0
```

Reboot the Nintendo Switch.
**Note**: Verbose logging introduces significant input lag. Use it only for debugging.


## Live control with Ultrahand
The release ships an [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay) package (`/switch/.packages/sys-con/`). It needs Ultrahand 2.4.5 or later: older versions show the items but only Mode and Restart console do anything.

- **Reload config**: reads `log_level`, `polling_thread_priority` and `preset` again, and applies every controller's button mapping again without disconnecting it. `controller_type` and colors apply on the next connection.
- **Preset**: switches the mapping preset live: `none` or `racing` (see [Mapping presets](#mapping-presets)).
- **Reconnect controllers**: drops and re-detects every controller.
- **Debug log**: switches `log_level` between Debug and Info, live.
- **Mode**: writes `mode=` (applies after a console restart).
- **sys-con running**: stops or starts sys-con. `mode=hiddbg` only: in `mitm` mode sys-con only stops with the console.

Reload, Reconnect, Preset and Debug log show only while sys-con runs.


## Configure a controller
When a new controller is connected, sys-con tries to determine the best profile for this new controller.
In most cases the dpad and joystick will work fine, the buttons may not be mapped correctly by default (and in rare cases the right stick may be reversed or not working). If this is the case, you will need to map the buttons yourself using the procedure below:

### From the Switch directly

1. Connect your controller to the Nintendo Switch.

2. Open the input test menu: 
   On the Switch, go to:  
   Settings → Controllers & Sensors → Test Input Devices

3. **Test each button.**
   Press every button on the controller and write down or memorize how the Switch reports each input.  
   Your goal here is to understand the correct mapping for your specific controller.

4. **Edit your sys-con configuration.**
   On the SD card, open:  
   ```
   /config/sys-con/config.ini
   ```  
   Locate the section corresponding to your controller’s **VID-PID**, which looks like:  
   ```
   [vid-pid]
   ```  
   This section is usually added automatically when sys-con detects an unknown controller.  
   Most of the time, it will be at the bottom of the file.

#### Tips for Faster Iteration

The `config.ini` file is reloaded **every time you plug in a controller**.  
To speed up testing:

1. Install **vgedit** on your Switch:  
   https://github.com/vgmoose/vgedit/releases  
2. **Unplug the controller**  
3. Edit `config.ini` directly from the Switch using vgedit  
4. **Re-plug the controller** to reload the config  
5. Test your changes immediately  

This allows very quick trial-and-error cycles.

#### Typical configuration
```
[0810-0001]
B=1
A=2
Y=3
X=4
L=5
R=6
ZL=7
ZR=8
minus=9
plus=10
home=11
capture=12
rstick_left=-Rz
rstick_right=+Rz
rstick_up=-Z
rstick_down=+Z
``` 
Where ButtonName (A, B, Y, X ...) need to be assign to a ButtonID (1,2,3,4,5 ...)
Now, according to what you found in step 2, you need to match ButtonName with ButtonID.
For example, if you found that 'B' is reversed with 'A', just swap the ButtonID:
```
B=2
A=1
```

### Button mapping

The following is the complete list of mappable buttons for the Switch controller:
```
lstick_left=
lstick_right=
lstick_up=
lstick_down=
rstick_left=
rstick_right=
rstick_up=
rstick_down=
B=
A=
Y=
X=
L=
R=
ZL=
ZR=
minus=
plus=
lstick_click=
rstick_click=
dpad_up=
dpad_down=
dpad_left=
dpad_right=
capture=
home=
simulate_<BUTTON>=
```

**Possible Values:**

 - **1 to 31**: Represent the Button ID of the controller
 - **X, -X, Y, -Y, Z, -Z, Rz, -Rz, Rx, -Rx, Ry, -Ry, Slider, -Slider, Dial, -Dial, Brake, -Brake, Accelerator, -Accelerator**: Represents the analog inputs (e.g., joystick, slider).
 - **None** (or **0**): Unmapped.
 - **A button name** (stick directions only, e.g. `rstick_up=ZR`): the stick follows that button: the trigger's travel when the button is bound to an analog axis, full deflection when it is bound to a pin. The button then sends no press of its own. X and Y name the axes here, not the buttons.
 - **32 to 35**:  Represents the hat switch (D-Pad) directions:
   - `32` — `dpad_up`
   - `33` — `dpad_down`
   - `34` — `dpad_left`
   - `35` — `dpad_right`

### Mapping presets
`preset=` in `[global]` names a profile section that applies over every controller's own mapping, after its `[VID-PID]` section. `none` turns it off. The Ultrahand package switches it live.

The shipped `racing` preset drives the right stick with the triggers, for games that read an analog throttle and brake from the stick:
```
[racing]
rstick_up=ZR
rstick_down=ZL
```
A preset is an ordinary profile section, so you can write your own and set `preset=` to its name.

### Deadzone & Factor configuration

You can adjust the deadzone and factor for each analog input to fine-tune the controller response.
 - **Deadzone:** Defines a region around the neutral position of an analog stick where inputs are ignored, preventing unintended movements.
 - **Factor:** Adjusts the input scaling, allowing for compensation if the controller isn't reaching its full range of motion.

```
deadzone_x=20
deadzone_y=20
deadzone_z=20
deadzone_rz=20
deadzone_rx=5
deadzone_ry=5
deadzone_slider=20
deadzone_dial=20
deadzone_brake=20
deadzone_accelerator=20

factor_x=100
factor_y=100
factor_z=100
factor_rz=100
factor_rx=100
factor_ry=100
factor_slider=100
factor_dial=100
factor_brake=100
factor_accelerator=100
```

All these values are in percentages
- Typical deadzone range: 0% to 30%
- Typical Factor range: 100% to 150%

### Home & Capture shortcuts
By default, the **HOME** and **CAPTURE** can be triggered by pressing `Minus + DPAD_DOWN` and `Minus + DPAD_UP`, respectively. Minus button is often mapped to the select button.

### Simulating buttons
You can simulate buttons by combining multiple button presses.
For example:
```
simulate_L=minus+plus
simulate_A=L+R
simulate_rstick_click=ZL
```
This configuration allows you to trigger specific buttons using combinations of other buttons, offering more flexibility in custom mappings.

### Rumble strength

`rumble_strength` scales the rumble a game asks for, in percent from 0 to 400 (default 100),
and never goes past what the controller can do. `0` turns rumble off. Like every controller
key it goes under `[default]`, a profile or a controller's own section:

```
[xboxone]
rumble_strength=60
```

### Rumble on a controller without a dedicated driver

Controllers sys-con has a driver for (`xbox`, `xbox360`, `xbox360w`, `xboxone`, `dualshock3`,
`switch`, `switch2pro`, `wii` — the Wii U GameCube adapter —, `sinput`, `steam2026` and `xboxadapter`) rumble on their own.
Any other pad is handled as a generic HID device, and for those you can describe the rumble
report yourself with `vibration=`:

```
[054c-09cc] ;DualShock 4 v2
vibration=05 01 00 00 RR LL 00*26
```

The value is the output report written out in hex, with the amplitudes left as placeholders:

| Placeholder     | Meaning                                                  |
|-----------------|----------------------------------------------------------|
| `LL`            | low frequency (heavy) motor, one byte                     |
| `RR`            | high frequency (light) motor, one byte                    |
| `LLLL` / `RRRR` | two bytes, most significant first                         |
| `llll` / `rrrr` | two bytes, least significant first                        |
| `00*26`         | repeats the byte before it, 26 bytes in total             |

Spaces are ignored, everything else is sent as written, and the report goes to the
controller's output endpoint, or as a HID `SET_REPORT` on the control pipe when the controller
has none. sys-con sends it once with both motors at 0 when the controller is plugged. A
report cannot be longer than 64 bytes, and anything that is not a hex pair, a placeholder or a repeat is refused with an error in the log.
Capture a rumble report from the PC driver with Wireshark
(see [WiresharkCapture.md](WiresharkCapture.md)) to find the bytes for a pad that is
not in `config.ini` yet.

Rumble is only delivered to the pad in `mode=mitm`.
