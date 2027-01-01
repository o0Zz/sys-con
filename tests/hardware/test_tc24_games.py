"""doc/TestPlan.md TC24: the first game on the Home Menu launched and closed --games times.

Each launch is intercepted by the MITM and reacts to the pad, each closed game is reaped, and
the heap stops growing. #143 was a closed game kept alive by a leaked handle, with a black
screen on the next launch.
"""

import re
import time

import pytest

HEAP_GROWTH_MAX = 4096


@pytest.mark.mode("mitm")
def test_tc24_game_launched_and_closed_again_and_again(console, options):
    console.attach_autopilot_pad()
    start = len(console.read_log())
    for i in range(options.games):
        since = len(console.read_log())
        console.to_first_game()
        console.tap("A", wait=5)
        console.tap("A", wait=2)  # the first profile
        hooked = console.wait_for_log(r"HidMitm: CreateAppletResource hooked for program (0x01\w+)", since, 90)
        if not hooked:
            console.screenshot("tc24-%02d-not-started" % i)
            console.save_log("tc24")
            console.close_game()
        assert hooked, "launch %d: no game intercepted" % (i + 1)

        time.sleep(10)
        console.tap("A", wait=4)  # past the title screen, through the MITM
        console.screenshot("tc24-%02d" % i)
        console.close_game()
        reaped = console.wait_for_log(r"is not running anymore, remove it", since, 60)
        if not reaped:
            console.screenshot("tc24-%02d-not-closed" % i)
            console.save_log("tc24")
        assert reaped, "launch %d: the closed game was not reaped" % (i + 1)

    log = console.save_log("tc24")[start:]
    heaps = [int(heap) for heap in re.findall(r"Heap after a client left: (\d+)", log)]
    if len(heaps) >= 3:
        assert heaps[-1] - heaps[1] <= HEAP_GROWTH_MAX, "heap after each close: %s" % heaps
    assert not console.errors(log)
