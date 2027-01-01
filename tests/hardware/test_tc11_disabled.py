"""doc/TestPlan.md TC11: mode=disabled exits at startup."""

import pytest


@pytest.mark.mode("disabled")
def test_tc11_disabled_exits_at_startup(console):
    lines = [line for line in console.read_log().splitlines() if line.strip()]
    exits = [i for i, line in enumerate(lines) if "sys-con is disabled (mode=disabled) - exiting" in line]
    assert exits, "no exit line"
    assert len(lines) == exits[-1] + 1, "logged after the exit: %s" % lines[exits[-1] + 1:]
