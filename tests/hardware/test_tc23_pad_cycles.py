"""doc/TestPlan.md TC23: the network pad connected and disconnected --cycles times.

Every connect attaches a virtual pad and every disconnect releases it, always as the same player,
and the heap stops growing once the first cycles have warmed up the allocator.
"""

import re
import time

import pytest

from rig import NETWORK_PAD

WARMUP_CYCLES = 10
# sbrk moves by at least a page: a leak of a few bytes per cycle shows within a hundred.
HEAP_GROWTH_MAX = 4096


@pytest.mark.parametrize("mode", [pytest.param("hiddbg", marks=pytest.mark.mode("hiddbg")),
                                  pytest.param("mitm", marks=pytest.mark.mode("mitm"))])
def test_tc23_network_pad_connects_again_and_again(console, options, mode):
    cycles = options.cycles
    console.close_pad()
    since = len(console.read_log())
    pad = console.new_pad()
    try:
        for _ in range(cycles):
            pad.connect()
            pad.neutral()
            time.sleep(0.6)
            pad.disconnect()
            time.sleep(0.6)
    finally:
        pad.close()
    time.sleep(2)
    log = console.save_log("tc23-" + mode)[since:]

    attached = re.findall(r"GamepadHandler\[%s\] Created the device for input: 0(?:, the console gave it player (\d))?" % NETWORK_PAD, log)
    released = re.findall(r"GamepadHandler\[%s\] Released the hiddbg device of input: 0 \(Error: 0x(\w+)\), heap (\d+)" % NETWORK_PAD, log)
    assert len(attached) == cycles, "%d attaches for %d connects" % (len(attached), cycles)
    assert len(released) == cycles, "%d releases for %d disconnects" % (len(released), cycles)
    assert all(rc == "00000000" for rc, _ in released), "a release failed: %s" % sorted({rc for rc, _ in released})
    if mode == "mitm":
        assert len({player for player in attached}) == 1, "players %s" % sorted({player for player in attached})

    heaps = [int(heap) for _, heap in released]
    if cycles > WARMUP_CYCLES:
        growth = heaps[-1] - heaps[WARMUP_CYCLES - 1]
        assert growth <= HEAP_GROWTH_MAX, "heap %d after %d cycles, %d after %d (+%d)" % (
            heaps[WARMUP_CYCLES - 1], WARMUP_CYCLES, heaps[-1], cycles, growth)
    assert not console.errors(log)
