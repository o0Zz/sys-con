"""Startup in each mode: doc/TestPlan.md TC1, TC3, TC13 and TC14."""

import pytest

from rig import NETWORK_PAD


@pytest.mark.mode("hiddbg")
def test_tc01_log_is_recreated(rig):
    rig.delete_log()
    rig.boot("hiddbg", force=True)
    raw = rig.retry(lambda: rig.api.read_file("/config/sys-con/log.txt")).decode("utf-8", "replace")
    # The sys-con being replaced writes its shutdown to the new file before this boot starts.
    assert "SYS-CON started" in raw and "Heap after startup" in raw


@pytest.mark.mode("hiddbg")
def test_hiddbg_starts_cleanly(console):
    log = console.read_log()
    assert "Heap after startup" in log
    assert not console.errors(log)


@pytest.mark.mode("hiddbg")
def test_tc03_usb_pad_attaches(console):
    if not console.usb_pad:
        pytest.skip("no --usb-pad")
    assert "GamepadHandler[%s] Created the device" % console.usb_pad in console.read_log()


@pytest.mark.mode("hiddbg")
def test_tc14_usb_pad_shows_its_player(console):
    if not console.usb_pad:
        pytest.skip("no --usb-pad")
    log = console.read_log()
    if "GamepadHandler[%s] Input 0 shows player" % console.usb_pad not in log:
        pytest.skip("%s has no player LEDs" % console.usb_pad)
    assert "GamepadHandler[%s] Input 0 shows player 1" % console.usb_pad in log


@pytest.mark.mode("hiddbg")
def test_tc12_network_pad_registers(console):
    since = len(console.read_log())
    console.open_pad()
    console.close_pad()
    assert console.wait_for_log(r"GamepadHandler\[%s\] Created the device" % NETWORK_PAD, since, 30)


@pytest.mark.mode("mitm")
def test_tc13_mitm_starts_cleanly(console):
    log = console.read_log()
    assert "HidMitm: MITM installed on 'hid'" in log
    assert not console.errors(log)
