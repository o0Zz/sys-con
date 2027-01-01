"""doc/TestPlan.md TC12, step 3: without a [network] profile there is no network pad."""

import time

import pytest

from rig import NETWORK_PAD


@pytest.mark.mode("nonetwork")
def test_tc12_no_network_profile_no_pad(console):
    console.open_pad()
    console.close_pad()
    time.sleep(2)
    log = console.read_log()
    assert "NetworkPad: config.ini has no [network] profile - network controller disabled" in log
    assert "Controller[%s] plugged" % NETWORK_PAD not in log
