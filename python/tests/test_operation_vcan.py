# File/layer: python/tests/test_operation_vcan.py | pytest
# Testing: HARNESS, PythonTest.test_operation_vcan (Linux, vcan0): flash and
#          recover on the simulated module (havne-cli sim's flash=), where
#          the Windows fake J2534 DLL isn't
#
# socketcan reads no battery voltage, so a flash and a recover through
# socketcan://vcan0 against the simulated module (flash=1) are refused
# before anything is sent, with no own-file warning (vcan is no car link)
# and no recovery held. Skips without Linux or vcan0, without
# the write fixture, and fails instead under ECUIO_VCAN_REQUIRED=1 and
# ECUIO_PYTEST_REQUIRED=1, as the C++ vcan suites do.

import contextlib
import json
import os
import subprocess
import warnings

import pytest

import havne

from conftest import need_vcan, skip_or_fail, until

FLASH = "flash-code"
WORDS = {"parked": True, "battery_support": True, "may_unlock": True}
WRITER = os.environ.get("HAVNE_WRITE_FIXTURE", "")


@pytest.fixture
def kit(tmp_path):
    iface = need_vcan()
    if not WRITER:
        skip_or_fail("no cli_write_fixture (HAVNE_WRITE_FIXTURE)")
    folder = tmp_path / "backups"
    folder.mkdir()
    plugin, raw = tmp_path / "flash.json", tmp_path / "image.bin"
    done = subprocess.run([WRITER, str(plugin), str(folder), str(raw),
                           str(tmp_path / "plans.json")],
                          capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    names = json.loads(done.stdout)
    p = havne.Plugin(str(plugin))
    with havne.ConsentStore(tmp_path / "consent.json") as store:
        store.give(p, p.terms)
    return {"iface": iface, "plugin": p, "folder": folder, "current": names["current"],
            "store": tmp_path / "consent.json"}


@contextlib.contextmanager
def simulated(kit, flash="1"):
    sim = f"mock://sim?values=parked&kernel=1&flash={flash}"
    uri = f"socketcan://{kit['iface']}?identify=0&diagnose=0"
    with havne.Sim(sim, interface=kit["iface"]), \
            havne.ConsentStore(kit["store"]) as store, \
            havne.Session(uri, plugin=kit["plugin"]) as s:
        s.apply_consent(store)
        s.journal_folder(kit["folder"])
        s.start()
        until("the module's conversation talks",
              lambda: s.conversation("pcm").state == "talking")
        yield s


STARTS = [
    ("flash", lambda s, k: s.flash(FLASH, k["folder"], own_restore=True, **WORDS)),
    ("recover", lambda s, k: s.recover(FLASH, k["folder"], k["current"], **WORDS)),
]


@pytest.mark.parametrize("what, start", STARTS, ids=[r[0] for r in STARTS])
def test_a_write_on_the_simulated_module_is_refused_for_want_of_a_battery_reading(kit, what,
                                                                                 start):
    with simulated(kit) as s, warnings.catch_warnings():
        warnings.simplefilter("error")
        with pytest.raises(havne.Error) as refused:
            start(s, kit)
        assert refused.value.name == "NOT_IMPLEMENTED", refused.value.detail
        assert "reads no battery voltage" in refused.value.detail
        assert [r.state for r in s.recoveries()] == ["none"]
