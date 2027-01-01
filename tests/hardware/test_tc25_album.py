"""doc/TestPlan.md TC25: hbmenu opened through the Album and closed --album times.

hbmenu comes back with the same pid each time, and the MITM must mirror its new real view
rather than reuse the entry of the one before.
"""

import time

import pytest

from rig import ALBUM


@pytest.mark.mode("mitm")
def test_tc25_album_opened_and_closed_again_and_again(console, options):
    console.attach_autopilot_pad()
    start = len(console.read_log())
    for i in range(options.album):
        since = len(console.read_log())
        console.to_album()
        console.tap("A", wait=2)
        opened = console.wait_for_log(r"session accepted for program %s" % ALBUM, since, 60)
        if not opened:
            console.screenshot("tc25-%02d-not-opened" % i)
            console.save_log("tc25")
        assert opened, "launch %d: hbmenu not intercepted" % (i + 1)

        time.sleep(5)
        console.screenshot("tc25-%02d" % i)
        console.home()  # closes the Album
        reaped = console.wait_for_log(r"is not running anymore, remove it", since, 60)
        assert reaped, "launch %d: the closed Album was not reaped" % (i + 1)

    assert not console.errors(console.save_log("tc25")[start:])
