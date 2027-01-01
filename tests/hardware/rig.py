"""The test console, as the hardware tests drive it.

Everything goes through sys-autopilot (tools/devtools/config.py names it) and sys-con's UDP
network pad. The Home Menu is driven blind, so every step that matters is confirmed in
sys-con's log; a test stops at the first step that does not show there rather than pressing on
into a screen it did not expect.
"""

import datetime
import hashlib
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "devtools"))
sys.path.insert(0, os.path.join(ROOT, "tools"))

import autopilot  # noqa: E402
import build as build_mod  # noqa: E402
import config  # noqa: E402
import networkpad  # noqa: E402
import pad as pad_mod  # noqa: E402
import repo  # noqa: E402

NETWORK_PAD = "ffff-0001"
ALBUM = "0x010000000000100D"
# Errors every boot of this rig logs: an obsolete key, and the USB pad mode=mitm cannot attach
# at boot (doc/TestPlan.md, TC13).
KNOWN_ERRORS = ("Unknown key", "published no single npad")


class Rig:
    def __init__(self, usb_pad=None):
        self.cfg = config.Config()
        self.api = autopilot.Autopilot(self.cfg)
        self.tid = repo.title_id()
        self.host = pad_mod.host_from_url(self.cfg.url)
        self.usb_pad = usb_pad
        self.out_dir = os.path.join(repo.DEBUG_DIR, "hardware-" + datetime.datetime.now().strftime("%Y%m%d-%H%M%S"))
        os.makedirs(self.out_dir, exist_ok=True)
        self.original_config = self.retry(lambda: self.api.read_file(config.CONFIG_PATH)).decode("utf-8")
        with open(os.path.join(self.out_dir, "config.ini.orig"), "w", encoding="utf-8", newline="") as f:
            f.write(self.original_config)
        self.mode = None
        self.pad = None
        self.autopilot_pad = False
        self.log_file = ""
        self.log_text = ""

    # --- transport -----------------------------------------------------------------------

    def retry(self, fn, tries=8):
        for attempt in range(tries):
            try:
                return fn()
            except Exception as e:  # sys-autopilot drops requests under load
                if attempt == tries - 1:
                    raise
                print("  (retry %d: %s)" % (attempt + 1, e), file=sys.stderr, flush=True)
                time.sleep(6)

    def read_log(self):
        """Everything sys-con logged since this boot, a text that only grows: positions in it
        stay valid across sys-con starting its log over at 1 MiB, which a pad tapping at
        log_level=1 reaches within a few game launches."""
        raw = self.retry(lambda: self.api.read_file(config.LOG_PATH)).decode("utf-8", "replace")
        if self.log_file and raw.startswith(self.log_file):
            self.log_text += raw[len(self.log_file):]
        elif self.log_file or "SYS-CON started" not in raw:
            self.log_text += raw
        else:
            start = raw.rfind("SYS-CON started")
            self.log_text = raw[raw.rfind("\n", 0, start) + 1:]
        self.log_file = raw
        return self.log_text

    def save_log(self, name):
        text = self.read_log()
        with open(os.path.join(self.out_dir, name + ".log"), "w", encoding="utf-8") as f:
            f.write(text)
        return text

    def wait_for_log(self, pattern, since, timeout):
        """The first match of `pattern` in the log past `since` characters, or None."""
        deadline = time.time() + timeout
        while True:
            match = re.search(pattern, self.read_log()[since:])
            if match or time.time() > deadline:
                return match
            time.sleep(5)

    def errors(self, text):
        return [line for line in text.splitlines() if "|E|" in line and not any(known in line for known in KNOWN_ERRORS)]

    def screenshot(self, name):
        with open(os.path.join(self.out_dir, name + ".jpg"), "wb") as f:
            f.write(self.retry(lambda: self.api.screenshot()))

    def crash_files(self):
        files = set()
        for folder in ("/atmosphere/crash_reports", "/atmosphere/fatal_errors"):
            files |= {folder + "/" + name for name in self.retry(lambda: self.api.list_dir(folder))}
        return files

    def delete_log(self):
        self.retry(lambda: self.api.delete_file(config.LOG_PATH, self.tid))

    # --- config and boots ----------------------------------------------------------------

    def put_config(self, text):
        self.retry(lambda: self.api.write_file(config.CONFIG_PATH, text.encode("utf-8"), self.tid, allow_config=True))
        if self.retry(lambda: self.api.read_file(config.CONFIG_PATH)).decode("utf-8") != text:
            raise RuntimeError("config.ini did not read back as written")

    def config_for(self, mode):
        """The console's own config.ini, at Debug (the heap lines), in the given mode. `nonetwork`
        is mode=hiddbg without the [network] profile."""
        text = self.original_config
        keys = {"mode": "hiddbg" if mode == "nonetwork" else mode, "log_level": "1"}
        for key, value in keys.items():
            text, count = re.subn(r"(?m)^%s=.*$" % key, "%s=%s" % (key, value), text, count=1)
            if count != 1:
                raise RuntimeError("config.ini has no %s= line to set" % key)
        if mode == "nonetwork":
            text, count = re.subn(r"(?ms)^\[network\][^\[]*", "", text, count=1)
            if count != 1:
                raise RuntimeError("config.ini has no [network] profile to remove")
        return text

    def reboot(self):
        self.close_pad()
        self.autopilot_pad = False
        self.log_file = ""
        self.log_text = ""
        self.retry(lambda: self.api.power_restart())
        time.sleep(20)
        self.retry(lambda: self.api.wait_until_alive())
        # sys-con is up by then, the MITM and the network pad take longer.
        time.sleep(55 if self.mode == "mitm" else 40)

    def boot(self, mode, force=False):
        """Reboots into `mode` unless the console already runs it; the boot's log is saved."""
        if self.mode == mode and not force:
            return
        self.put_config(self.config_for(mode))
        self.mode = mode
        self.reboot()
        self.save_log("boot-%s-%s" % (mode, datetime.datetime.now().strftime("%H%M%S")))

    def restore(self):
        self.put_config(self.original_config)
        self.mode = None
        self.reboot()
        self.save_log("restored")

    def deploy(self):
        for command in ("test", "build"):
            done = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "devtools"), command], capture_output=True, text=True)
            if done.returncode != 0:
                raise RuntimeError("devtools %s failed: %s" % (command, done.stdout[-500:]))
        build_id = build_mod.current_build_id()
        data = open(build_mod.archived_nsp(build_id), "rb").read()
        remote = config.exefs_path(self.tid)
        # Uploaded next to the running sys-con and started by the next boot: stopping a sys-con
        # that holds the hid MITM aborts sm.
        self.retry(lambda: self.api.write_file(remote, data, self.tid), tries=3)
        if self.retry(lambda: self.api.hash_file(remote)).get("hash", "").lower() != hashlib.sha256(data).hexdigest():
            raise RuntimeError("uploaded exefs.nsp does not match the build")
        build_mod.record_deploy(build_id)
        self.mode = None
        return build_id

    # --- input ---------------------------------------------------------------------------

    def new_pad(self):
        return networkpad.NetworkPad(self.host, config.NETWORK_PAD_PORT)

    def open_pad(self):
        if self.pad is None:
            self.pad = self.new_pad()
            self.pad.connect()
            self.pad.neutral()
            time.sleep(1)
            self.to_home_menu()
        return self.pad

    def close_pad(self):
        if self.pad is not None:
            self.pad.disconnect()
            self.pad.close()
            self.pad = None

    def tap(self, *buttons, wait=1.5):
        self.open_pad().tap(*buttons)
        time.sleep(wait)

    def to_home_menu(self):
        """Past the wake screen and "press the same button three times", which a new pad brings
        up: LEFT is harmless on the Home Menu, where the shoulder buttons page and UP selects a
        user."""
        if self.pad is None:
            self.open_pad()
            return
        for _ in range(3):
            for _ in range(4):
                self.pad.tap("DPAD_LEFT")
                time.sleep(0.05)
            time.sleep(2)

    def hold_left(self):
        # Single taps get lost while the Home Menu scrolls; the held repeat always reaches the
        # end of the row.
        self.pad.press("DPAD_LEFT", hold=5)
        self.pad.release("DPAD_LEFT")
        time.sleep(1)

    def to_first_game(self):
        """The first game tile, wherever the cursor was: DOWN lands on the icon row from either
        row and stays there, UP from it is the game row."""
        self.to_home_menu()
        self.tap("DPAD_DOWN", wait=1)
        self.tap("DPAD_UP", wait=1)
        self.hold_left()

    def to_album(self):
        self.to_home_menu()
        self.tap("DPAD_DOWN", wait=1)
        self.hold_left()
        for _ in range(3):  # Online, News, eShop, Album
            self.tap("DPAD_RIGHT", wait=1)

    def attach_autopilot_pad(self):
        """The UDP pad's HOME does nothing; sys-autopilot's own pad does, once sys-autopilot
        holds hid:dbg again and its pad is attached."""
        if self.autopilot_pad:
            return
        self.api.reopen_input()
        self.retry(lambda: self.api._json("POST", "/controller/attach", body=b"{}", content_type="application/json"))
        self.autopilot_pad = True
        time.sleep(2)
        self.close_pad()
        self.open_pad()

    def close_game(self):
        self.home()
        self.tap("X", wait=2)
        self.tap("A", wait=2)

    def home(self):
        self.attach_autopilot_pad()
        self.retry(lambda: self.api._json("POST", "/input/tap", body=b'{"buttons":["HOME"],"durationMs":150}',
                                          content_type="application/json"))
        time.sleep(3)
