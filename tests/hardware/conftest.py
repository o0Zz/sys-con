"""Hardware tests: sys-con on the real console, with nobody in front of it.

    python -m pytest tests/hardware --switch -v [--deploy] [--usb-pad 045e-028e]
                     [--cycles 100] [--games 10] [--album 10]

Without --switch every test is skipped, so a stray pytest run never touches the console. The
tests are grouped by the mode they need (`@pytest.mark.mode(...)`) and the console is rebooted
only when the mode changes. The console's config.ini is restored, and the console rebooted into
it, at the end of the session whatever happened; a new crash report or fatal error fails it.
Logs and screenshots go to debug/hardware-<date>/.

Rig: the boot2 flag in place (sys-con starts at boot), network_controller=1 with the [network]
profile in config.ini, a game as the first Home Menu tile and the profile to use first in the
profile picker. Each test names its case in doc/TestPlan.md.
"""

import pytest

from rig import Rig
import lock as lock_mod  # tools/devtools, on the path once rig is imported
import repo

MODE_ORDER = ["hiddbg", "nonetwork", "disabled", "mitm"]


def pytest_addoption(parser):
    group = parser.getgroup("switch", "hardware tests on the real console")
    group.addoption("--switch", action="store_true", help="run the hardware tests")
    group.addoption("--deploy", action="store_true", help="host tests, build and deploy the working tree first")
    group.addoption("--usb-pad", help="VID-PID of a USB pad plugged in the console, e.g. 045e-028e")
    group.addoption("--cycles", type=int, default=100, help="network pad connects per mode")
    group.addoption("--games", type=int, default=10, help="game launches")
    group.addoption("--album", type=int, default=10, help="hbmenu launches through the Album")


def pytest_configure(config):
    config.addinivalue_line("markers", "mode(name): the sys-con mode the test needs (%s)" % ", ".join(MODE_ORDER))


def mode_of(item):
    marker = item.get_closest_marker("mode")
    if marker is None:
        raise pytest.UsageError("%s has no @pytest.mark.mode" % item.nodeid)
    return marker.args[0]


def pytest_collection_modifyitems(config, items):
    if not config.getoption("--switch"):
        skip = pytest.mark.skip(reason="hardware test: needs --switch")
        for item in items:
            item.add_marker(skip)
        return
    items.sort(key=lambda item: MODE_ORDER.index(mode_of(item)))


@pytest.fixture(scope="session")
def rig(request):
    options = request.config.option
    with lock_mod.Lock(repo.LOCK_PATH, purpose="hardware tests"):
        rig = Rig(usb_pad=options.usb_pad)
        crashes_before = rig.crash_files()
        if options.deploy:
            print("deployed build %s" % rig.deploy())
        try:
            yield rig
        finally:
            rig.close_pad()
            rig.restore()
            new = sorted(rig.crash_files() - crashes_before)
            print("artifacts in %s" % rig.out_dir)
            assert not new, "new crash reports or fatal errors: %s" % ", ".join(new)


@pytest.fixture
def console(rig, request):
    """The rig, booted into the test's mode."""
    rig.boot(mode_of(request.node))
    return rig


@pytest.fixture
def options(request):
    return request.config.option
