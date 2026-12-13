
import os
import struct
import sys
import time

import pytest

import havne

if sys.platform not in ("win32", "linux"):
    pytest.skip("J2534 needs Windows or Linux", allow_module_level=True)

FAKE = os.environ.get("HAVNE_FAKE_J2534_DLL", "")
SURROGATE = ("ECUIO_SURROGATE_X64_EXE"
             if sys.platform == "win32" and struct.calcsize("P") == 8
             else "ECUIO_SURROGATE_EXE")

def test_the_fake_dll_through_the_surrogate():
    assert FAKE and os.path.isfile(FAKE), "ctest names the fake DLL"
    assert os.path.isfile(os.environ.get(SURROGATE, "")), f"ctest names {SURROGATE}"
    with havne.Session("j2534://" + FAKE.replace("\\", "/")) as s:
        assert s.info.backend == havne.c.ECUIO_BACKEND_J2534_SURROGATE
        values = s.values()
        s.start()
        rpm = []
        until = time.monotonic() + 15
        while not rpm and time.monotonic() < until:
            rpm = [v for v in values.read(0.2) if v.name == "RPM"]
        until = time.monotonic() + 15
        while not s.vin(0) and time.monotonic() < until:
            time.sleep(0.05)
        assert rpm, "the fake's ECU answered 01 0C"
        assert s.vin(0) == "FAKEJ2534VIN00001"

def test_the_vin_comes_while_the_rest_of_the_identification_is_out(monkeypatch):
    monkeypatch.setenv("ECUIO_FAKE_HELD_SERVICE", "22")
    with havne.Session("j2534://" + FAKE.replace("\\", "/")) as s:
        s.start()
        until = time.monotonic() + 4
        while not s.vin(0) and time.monotonic() < until:
            time.sleep(0.05)
        assert s.vin(0) == "FAKEJ2534VIN00001"
        ident = s.identity(0)
        assert ident.flags & havne.c.ECUIO_IDENTITY_VIN
        assert not ident.flags & havne.c.ECUIO_IDENTITY_COMPLETE

def test_a_scan_in_the_extended_session_reports_its_session():
    uri = ("j2534://" + FAKE.replace("\\", "/") +
           "?profile=uds-generic&did=1E1C&did=D200-D203&session=03"
           "&identify=0&diagnose=0")
    with havne.Session(uri) as s:
        s.start()
        until = time.monotonic() + 15
        report = s.support(0)
        while (not report.flags & havne.c.ECUIO_SUPPORT_SCAN_COMPLETE and
               time.monotonic() < until):
            time.sleep(0.05)
            report = s.support(0)
        assert report.flags & havne.c.ECUIO_SUPPORT_SCAN_COMPLETE
        assert report.session_asked == 3
        assert report.session == 3
        assert report.session_state == havne.c.ECUIO_SESSION_STATE_ENTERED
        assert report.flags & havne.c.ECUIO_SUPPORT_EXTENDED
        assert report.session_entries == 1
        assert report.scan_found == 1, "D200, answered in the session alone"

def test_session_state_says_the_session_in_havne_clis_words():
    from conftest import cli
    uri = ("j2534://" + FAKE.replace("\\", "/") +
           "?profile=uds-generic&did=1E1C&did=D200-D203&session=03"
           "&identify=0&diagnose=0")
    with havne.Session(uri) as s:
        s.start()
        until = time.monotonic() + 15
        while (not s.support(0).flags & havne.c.ECUIO_SUPPORT_SCAN_COMPLETE and
               time.monotonic() < until):
            time.sleep(0.05)
        state = s.session_state(0)
    assert state is not None
    assert state.state == "entered" and state.session == "03" and state.nrc is None
    assert state.entries == 1 and state.lost == 0
    lines = cli("stream", uri, "--until-scanned")
    ours = {k: v for k, v in state._asdict().items()}
    theirs = [x for x in lines if x.get("type") == "session"][-1]
    assert {k: theirs[k] for k in ours if k != "ecu"} ==         {k: v for k, v in ours.items() if k != "ecu"}
    assert theirs["ecu"] == state.ecu
    plain = uri.replace("&session=03", "")
    with havne.Session(plain) as s:
        s.start()
        assert s.session_state(0) is None
