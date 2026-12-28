# Network controller (for testing)
sys-con can present a controller that is driven from a PC over the network instead of by
hardware, so input can be scripted without anything plugged in. It is **disabled by default**.

Edit `/config/sys-con/config.ini`:

```
[global]
network_controller=1
network_controller_port=56789
```

Reboot the Nintendo Switch, then from a PC on the same network:

```bash
python tools/networkpad.py --host <switch-ip> tap A
python tools/networkpad.py --host <switch-ip> --hold 1 stick left 0 1
python tools/networkpad.py --host <switch-ip> buttons      # list the button names
```

The pad appears on the console when the first packet arrives, and holds whatever state it was
last sent — so a button stays pressed until something releases it. `tools/networkpad.py` is also
importable if you would rather script it:

```python
from networkpad import NetworkPad
with NetworkPad("192.168.1.42") as pad:
    pad.tap("A")
    pad.stick("left", 0.0, 1.0, hold=0.5)
```

Its button mapping lives in the `[network]` profile in `config.ini` and can be remapped like any
other controller. That profile (with `driver=network`) and the `[ffff-0001]` section pointing at it
(`profile=network`) are both required: the network pad is never auto-added, and without them sys-con
logs `NetworkPad: config.ini has no [network] profile - network controller disabled` and creates no
pad. If you are upgrading with your own `config.ini`, copy both sections from the new one.

> **This opens a UDP port that anyone on your network can send button presses to.** There is no
> authentication. Leave `network_controller=0` unless you are actively testing.
