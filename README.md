<h1 align="center">sys-con</h1>

<p align="center">
  <b>Play your Nintendo Switch with the USB controller you already own.</b><br>
  PlayStation, Xbox, Steam, PC gamepads, arcade sticks, wheels: plug it in and play.
</p>

<p align="center">
  <a href="https://github.com/o0Zz/sys-con/releases/latest"><img src="https://img.shields.io/github/v/release/o0Zz/sys-con?label=download" alt="Latest release"></a>
  <a href="https://github.com/o0Zz/sys-con/releases"><img src="https://img.shields.io/github/downloads/o0Zz/sys-con/total" alt="Downloads"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/o0Zz/sys-con" alt="License"></a>
  <a href="https://ko-fi.com/o0Zzz"><img src="https://img.shields.io/badge/Ko--fi-Buy%20me%20a%20coffee-FF5E5B?logo=kofi&logoColor=white" alt="Ko-fi"></a>
</p>

sys-con is a sysmodule for Atmosphère that runs in the background and makes any USB gamepad
show up as a native Switch controller: in the Home Menu, in every game, in homebrew. No
adapter to buy, no PC in the middle.

## Why sys-con

- **Almost any USB controller.** Every HID and XInput gamepad, joystick and wheel, plus
  dedicated drivers for the popular ones.
- **Plug and play.** A new controller is detected, given the best driver and added to the
  configuration on its own.
- **Rumble and motion** in games and homebrew, on controllers that have them.
- **Local multiplayer.** Plug in several controllers, or pair up to 4 Xbox controllers to one
  Xbox Wireless Adapter.
- **Remap everything.** Buttons, sticks, deadzones and combos, per controller. Presets such as
  `racing` put analog triggers on the stick.
- **Live control from [Ultrahand](https://github.com/ppkantorski/Ultrahand-Overlay).** Reload
  mappings, switch presets and reconnect controllers without leaving your game.
- **Keyboard and mouse** support (experimental).
- **Single Joy-Con mode** for games that only accept sideways Joy-Cons.

## Supported controllers

| Family      | Examples                                                                 |
|-------------|--------------------------------------------------------------------------|
| PlayStation | DualShock 3, DualShock 4, DualSense                                      |
| Xbox        | Original Xbox, Xbox 360 (wired and wireless receiver), Xbox One, Series, Xbox Wireless Adapter for Windows |
| Steam       | Steam Controllers                                                        |
| SInput      | [SInput](https://github.com/HandHeldLegend/SInput-HID) pads: Hand Held Legend ProGCC / GC Ultimate, Void Gaming, ... |
| Nintendo    | Switch 2 Pro Controller, Switch Pro Controller and GameCube adapters (the last two left to the console by default) |
| Generic     | Any PC gamepad, joystick, arcade stick or wheel                          |

See the full list of [tested controllers](doc/TestedControllers.md).
sys-con is **USB only**. For Bluetooth controllers, use ndeadly's
[MissionControl](https://github.com/ndeadly/MissionControl).

## Get started

1. Download the latest zip from the [releases page](https://github.com/o0Zz/sys-con/releases/latest).
2. Extract it to the root of your SD card.
3. Reboot the Switch, plug in your controller and play.

Buttons not where you expect them? Follow the [configuration guide](doc/Configuration.md#configure-a-controller). Every option is documented in the default [`config.ini`](config.ini).

## Documentation

| Topic                                                    | What you'll find                                         |
|----------------------------------------------------------|----------------------------------------------------------|
| [Configuration](doc/Configuration.md)                    | Modes, logs, Ultrahand, button mapping, deadzones, presets, rumble |
| [Xbox Wireless Adapter](doc/XboxWirelessAdapter.md)      | The firmware the adapter needs and where to get it       |
| [Single Joy-Con mode](doc/SingleJoyCon.md)               | Re-attaching a controller as a sideways Joy-Con          |
| [Keyboard and mouse](doc/KeyboardMouse.md)               | What works and what doesn't                              |
| [Troubleshooting](doc/Troubleshooting.md)                | Common issues and fixes                                  |
| [Network controller](doc/NetworkController.md)           | A scriptable virtual pad over UDP, for testing           |
| [Building from source](doc/Building.md)                  | Toolchain setup and build commands                       |
| [Architecture](doc/ARCHITECTURE.md)                      | How sys-con works inside                                 |

## Contributing

Every contribution helps, whether it is a mapping for your controller, a bug report or code.
Share your `config.ini` work and feedback in [Discussions](https://github.com/o0Zz/sys-con/discussions)
or open a [pull request](https://github.com/o0Zz/sys-con/pulls).

## Credits

- **Texita** for controller testing and mappings.
- **gingerphoenix10** for the Steam controller driver.
- **nikchester** for the racing mode idea ([analog-trigger-for-switch](https://github.com/nikchester/analog-trigger-for-switch)), which the racing preset comes from.
- **hagenbui** for the Xbox Wireless Adapter driver ([sys-con-wireless-adapter-xbox](https://github.com/hagenbui/sys-con-wireless-adapter-xbox)), a port of [xow](https://github.com/medusalix/xow) by **medusalix**.

## Support

If sys-con brings your controllers back to life, consider supporting its development:

[![ko-fi](https://img.shields.io/badge/Ko--fi-Buy%20me%20a%20coffee-FF5E5B?logo=kofi&logoColor=white)](https://ko-fi.com/o0Zzz)
