import contextlib
import ctypes
import gc
import json
import logging
import os
import signal
import sys
import threading
import time
import weakref

import pytest

import havne
from havne import c
from havne._core import lib

from conftest import Emulator, counted, nothing_made, replay_uri

def take(stream, n, seconds=10):
    out, until = [], time.monotonic() + seconds
    while len(out) < n and time.monotonic() < until and not stream.ended:
        out += stream.read(0.1)
    return out

def test_values_come_with_their_names_and_units():
    with havne.Session("mock://py") as s:
        assert "RPM" in [n for n, _ in s.signals.values()]
        values = s.values()
        s.start()
        got = take(values, 40)
    assert len(got) >= 40
    rpm = [v for v in got if v.name == "RPM"]
    assert rpm and rpm[0].unit == "RPM"
    assert all(v.text is None for v in got if v.kind not in (c.ECUIO_VALUE_TEXT, c.ECUIO_VALUE_HEX))
    times = [v.timestamp_us for v in got]
    assert times == sorted(times)

def test_a_slow_reader_s_drops_are_counted_and_said_once_each(caplog):
    with havne.Session("mock://py") as s:
        frames = s.frames(capacity=2)
        counter = s.frames()
        s.start()
        assert len(take(counter, 8, 30)) >= 8
        with caplog.at_level(logging.WARNING, logger="havne"):
            frames.read(0)
            first = frames.dropped
            frames.read(0)
    assert first > 0
    said = [r for r in caplog.records if "dropped so far" in r.getMessage()]
    assert len(said) == 1
    assert str(first) in said[0].getMessage()

def test_a_close_from_another_thread_ends_the_iteration():
    s = havne.Session("mock://py")
    values = s.values()
    s.start()
    seen = []
    reader = threading.Thread(target=lambda: seen.extend(v for v in values))
    reader.start()
    assert take_until(lambda: seen, 30), "a value reached the reader before the close"
    t = time.monotonic()
    s.close()
    reader.join(5)
    assert not reader.is_alive(), "the iteration ended"
    assert time.monotonic() - t < 5
    assert seen
    assert values.ended == "session closed"

def iterated_on_a_thread(stream, per_value=0.0):
    seen = []

    def run():
        for v in stream:
            seen.append(v)
            time.sleep(per_value)

    reader = threading.Thread(target=run, daemon=True)
    reader.start()
    return reader, seen

def test_a_close_while_the_reader_is_in_its_loop_body_ends_the_iteration():
    s = havne.Session("mock://py")
    values = s.values()
    s.start()
    reader, seen = iterated_on_a_thread(values, per_value=0.05)
    assert take_until(lambda: seen, 5), "values arrive"
    s.close()
    reader.join(5)
    assert not reader.is_alive(), "the iteration ended"
    assert values.ended == "session closed"

def take_until(cond, seconds):
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        if cond():
            return True
        time.sleep(0.02)
    return False

def ended(folder):
    with open(os.path.join(folder, "events.log"), encoding="utf-8") as f:
        return any(line.split("  ")[2:3] == ["end"] for line in f.read().splitlines())

def test_an_unclosed_session_collected_is_closed_in_close_s_order(tmp_path):
    s = havne.Session("mock://py")
    values = s.values()
    rec = s.record(tmp_path)
    s.start()
    assert take(values, 1), "the mock's values"
    folder, gone = rec.folder, weakref.ref(s)
    gc.disable()
    try:
        del s, values, rec
        assert gone() is None, "no cycle keeps the session: its last name closes it"
        assert ended(folder), "the recording ended when its session was dropped"
    finally:
        gc.enable()

def test_a_signal_label_is_the_static_name_until_the_car_names_its_sensors():
    with havne.Session("mock://py?profile=obd2") as s:
        names = {name: sid for sid, (name, unit) in s.signals.items()}
        assert s.signal_label(names["O2 S1 Voltage"]) == "O2 S1 Voltage"
        assert s.signal_label("RPM") == "RPM"
        with pytest.raises(ValueError):
            s.signal_label(70000)
        with pytest.raises(havne.Error) as e:
            s.signal_label(65535)
        assert e.value.name == "INVALID_ARGUMENT"


def test_a_mock_session_answers_its_plain_questions():
    with pytest.raises(havne.Error) as e:
        havne.Session("mock://py?flavor=red")
    assert e.value.name == "BAD_URI" and "flavor" in e.value.detail
    assert e.value.status == c.ECUIO_ERR_BAD_URI
    with havne.Session("mock://py") as s:
        assert s.info.backend == c.ECUIO_BACKEND_MOCK
        assert s.diagnostics(0).flags & c.ECUIO_DIAG_COMPLETE
        assert s.unsupported_signals() == [] and s.absent_signals() == []
        with pytest.raises(ValueError):
            s.clear(0)
        s.keep_awake(why="a desk")
        assert s.awake is False
        with pytest.raises(havne.Error) as e:
            s.keep_awake(why="w" * c.ECUIO_AWAKE_WHY_MAX)
        assert e.value.name == "INVALID_ARGUMENT"
        assert lib.ecuio_session_keep_awake(s._handle(), 2, None) == c.ECUIO_ERR_INVALID_ARGUMENT
        sid, (name, unit) = next(iter(s.signals.items()))
        for ok in ([sid], [name], []):
            s.set_focus(ok)
        with pytest.raises(KeyError):
            s.set_focus(["no such signal"])
        with pytest.raises(havne.Error) as e:
            s.set_focus([65000])
        assert e.value.name == "INVALID_ARGUMENT" and "65000" in e.value.detail
        for bad in (-1, 0x10000, True, 1.0, None):
            with pytest.raises(ValueError):
                s.set_focus([bad])
        for ms in (60000, 0):
            s.set_focus([sid], min_sweep_ms=ms)
        for bad in (-1, 1.5, True, None, 0x100000000):
            with pytest.raises(ValueError):
                s.set_focus([sid], min_sweep_ms=bad)
        s.set_focus([], no_rows=True)
        with pytest.raises(havne.Error) as e:
            s.set_focus([sid], no_rows=True)
        assert e.value.name == "INVALID_ARGUMENT" and "no rows" in e.value.detail
        s.start()
        s.set_focus([sid])
        assert s.session_state(0) is None
        with pytest.raises(havne.Error) as e:
            s.values()
        assert e.value.name == "INVALID_ARGUMENT"

def test_the_vin_waits_for_core_to_have_it_in(monkeypatch):
    def report(flags):
        ident = c.ecuio_channel_identity_t()
        ident.flags = flags
        ident.items = 2
        for i, (request, outcome, text) in enumerate(
                ((b"\x09\x02", c.ECUIO_IDENTITY_UNASKED, b""),
                 (b"\x22\xF1\x90", c.ECUIO_IDENTITY_ANSWERED, b"FAKEJ2534VIN00001"))):
            item = ident.list[i]
            for k, byte in enumerate(request):
                item.request[k] = byte
            item.length = len(request)
            item.outcome = outcome
            item.text = text
            item.text_length = len(text)
        return ident
    with havne.Session("mock://py") as s:
        assert s.vin(0) == ""
        monkeypatch.setattr(s, "identity", lambda channel=0: report(0))
        assert s.vin(0) == ""
        monkeypatch.setattr(s, "identity",
                            lambda channel=0: report(c.ECUIO_IDENTITY_VIN))
        assert s.vin(0) == "FAKEJ2534VIN00001"

def test_a_clear_passes_the_caller_s_word_for_the_engine_and_the_speed(monkeypatch):
    from havne import session as module
    calls = []
    monkeypatch.setattr(module.lib, "ecuio_session_clear_diagnostics_set",
                        lambda handle, targets, count, flags: calls.append(flags) or 0)
    with havne.Session("mock://py") as s:
        saved = s.diagnostics(0)
        for running in (False, True):
            for moving in (False, True):
                s.clear(0, saved, confirm=True, engine_running=running, moving=moving)
    assert calls == [0, c.ECUIO_CLEAR_ALLOW_MOVING, c.ECUIO_CLEAR_ALLOW_RUNNING,
                     c.ECUIO_CLEAR_ALLOW_RUNNING | c.ECUIO_CLEAR_ALLOW_MOVING]

def test_a_clear_of_several_channels_is_one_request(monkeypatch):
    from havne import session as module
    calls = []

    def take(handle, targets, count, flags):
        calls.append([(targets[k].channel, targets[k].generation)
                      for k in range(count)])
        return 0
    monkeypatch.setattr(module.lib, "ecuio_session_clear_diagnostics_set", take)
    with havne.Session("mock://py") as s:
        def diagnostics(channel=0, generation=99):
            d = c.ecuio_channel_diagnostics_t()
            d.generation = generation
            return d
        saved = [s._read_here(diagnostics(generation=5), 0),
                 s._read_here(diagnostics(generation=9), 1)]
        monkeypatch.setattr(s, "diagnostics", diagnostics)
        assert s.clear([0, 1], saved, confirm=True) == [5, 9]
        assert s.clear(1, saved[1], confirm=True) == 9
    assert calls == [[(0, 5), (1, 9)], [(1, 9)]]

def test_a_clear_without_the_script_s_saved_report_is_refused(monkeypatch):
    from havne import session as module
    calls = []
    monkeypatch.setattr(module.lib, "ecuio_session_clear_diagnostics_set",
                        lambda *args: calls.append(args) or 0)
    dids = "7E8:D100:u8,7E9:D101:u8"
    with havne.Session("mock://py?profile=uds-generic&diagnose=0&did=" + dids) as s:
        first, second = s.diagnostics(0), s.diagnostics(1)
        assert first.rx_id == 0x7E8 and second.rx_id == 0x7E9
        for channel, report in ((0, None), (0, first.generation), (0, s.module_codes(0)),
                                ([0, 1], [first]), ([0, 1], first), (0, second),
                                (["0"], [first])):
            with pytest.raises(ValueError):
                s.clear(channel, report, confirm=True)
        first.rx_id, second.rx_id = second.rx_id, first.rx_id
        with pytest.raises(ValueError):
            s.clear([0, 1], [second, first], confirm=True)
        with pytest.raises(ValueError):
            s.clear(0, True)
    assert calls == []

def test_a_report_an_earlier_session_read_is_refused(monkeypatch):
    from havne import session as module
    calls = []
    monkeypatch.setattr(module.lib, "ecuio_session_clear_diagnostics_set",
                        lambda *args: calls.append(args) or 0)
    with havne.Session("mock://py") as s:
        earlier = s.diagnostics(0)
    with havne.Session("mock://py") as s:
        now = s.diagnostics(0)
        assert (earlier.rx_id, earlier.generation) == (now.rx_id, now.generation)
        with pytest.raises(ValueError):
            s.clear(0, earlier, confirm=True)
        assert s.clear(0, now, confirm=True) == now.generation
    assert len(calls) == 1

def test_a_clear_of_several_channels_leaves_a_moved_report_out(monkeypatch):
    from havne import session as module
    calls = []
    reports = {0: 5, 1: 9, 2: 7}

    def take(handle, targets, count, flags):
        asked = [(targets[k].channel, targets[k].generation) for k in range(count)]
        calls.append(asked)
        reports[1] = 10
        return c.ECUIO_ERR_REPORT_CHANGED if (1, 9) in asked else 0
    monkeypatch.setattr(module.lib, "ecuio_session_clear_diagnostics_set", take)
    with havne.Session("mock://py") as s:
        def diagnostics(channel=0):
            d = c.ecuio_channel_diagnostics_t()
            d.generation = reports[channel]
            d.flags = c.ECUIO_DIAG_COMPLETE
            return d
        saved = [s._read_here(diagnostics(channel), channel) for channel in (0, 1, 2)]
        monkeypatch.setattr(s, "diagnostics", diagnostics)
        assert s.clear([0, 1, 2], saved, confirm=True) == [5, None, 7]
        reports.update({0: 6, 2: 8})
        with pytest.raises(havne.Error) as e:
            s.clear([0, 1, 2], saved, confirm=True)
        assert e.value.name == "REPORT_CHANGED"
    assert calls == [[(0, 5), (1, 9), (2, 7)], [(0, 5), (2, 7)], [(0, 5), (1, 9), (2, 7)]]

def test_a_clear_of_the_simulated_car_goes_through_core_s_gate():
    with havne.Session("mock://py?profile=obd2") as s:
        s.start()
        before = s.diagnostics(0)
        assert before.lists[c.ECUIO_DIAG_STORED].reported > 0
        s.clear(0, before, confirm=True)
        until = time.monotonic() + 10
        while time.monotonic() < until and s.diagnostics(0).clear == c.ECUIO_CLEAR_NONE:
            time.sleep(0.05)
        after = s.diagnostics(0)
        assert after.clear == c.ECUIO_CLEAR_CLEARED
        until = time.monotonic() + 10
        while time.monotonic() < until and not s.diagnostics(0).flags & c.ECUIO_DIAG_COMPLETE:
            time.sleep(0.05)
        assert s.diagnostics(0).lists[c.ECUIO_DIAG_STORED].reported == 0
        with pytest.raises(havne.Error) as e:
            s.clear(0, before, confirm=True)
        assert e.value.name == "REPORT_CHANGED"
        assert not s.diagnostics(0).flags & c.ECUIO_DIAG_CLEARING

@contextlib.contextmanager
def two_rpm_profile(name):
    obd2 = ctypes.POINTER(c.ecuio_signal_set_t)()
    assert lib.ecuio_profile_lookup(b"obd2", ctypes.byref(obd2)) == 0
    rpm = next(obd2.contents.defs[i] for i in range(obd2.contents.count)
               if obd2.contents.defs[i].name == b"RPM")
    defs = (c.ecuio_signal_def_t * 2)(rpm, rpm)
    defs[1].id = rpm.id + 1
    defs[1].message_id = 0x7E9
    channels = (c.ecuio_channel_decl_t * 2)()
    channels[0].rx_id, channels[0].tx_id = 0x7E8, 0x7E0
    channels[1].rx_id, channels[1].tx_id = 0x7E9, 0x7E1
    sset = c.ecuio_signal_set_t(layout_version=c.ECUIO_SIGNAL_SET_LAYOUT, count=2, defs=defs,
                                channel_count=2, channels=channels)
    v = c.ecuio_validation_t()
    assert lib.ecuio_profile_register(name.encode(), ctypes.byref(sset), ctypes.byref(v)) == 0,         v.code
    try:
        yield rpm.id
    finally:
        assert lib.ecuio_profile_unregister(name.encode()) == 0

def test_a_name_two_signals_have_is_refused_with_their_keys(tmp_path):
    keys = ["7E8:410C:2.0:16", "7E9:410C:2.0:16"]
    with two_rpm_profile("pytest-two-rpm"),             havne.Session(replay_uri("?profile=pytest-two-rpm")) as s:
        for ask in (lambda: s.set_focus(["RPM"]), lambda: s.ranked_signals(["RPM"]),
                    lambda: s.health_report(tmp_path / "x.json", "json",
                                            values=[("RPM", 800.0, 0)])):
            with pytest.raises(KeyError) as refused:
                ask()
            words = str(refused.value)
            assert "2 signals are named 'RPM'" in words, words
            assert keys[0] in words and keys[1] in words, words
        assert nothing_made(tmp_path, "x.json")
        s.set_focus(keys)
        report = s.health_report(tmp_path / "two.json", "json", utc_us=1,
                                 values=[(keys[0], 800.0, 0), (keys[1], 2000.0, 0)])
        assert report.values == 2
        body = json.loads((tmp_path / "two.json").read_text(encoding="utf-8"))
        assert sorted(k["value"] for k in body["key_values"]) == [800, 2000]
        with pytest.raises(KeyError):
            s.set_focus(["7EA:410C:2.0:16"])

@contextlib.contextmanager
def elm327_emulator():
    emu = Emulator("mock://emu?values=canned")
    try:
        yield f"elm327://127.0.0.1:{emu.port}"
    finally:
        emu.close()

def test_session_state_gives_a_refusal_its_code_and_nothing_else_does(monkeypatch):
    report = c.ecuio_channel_support_t()
    report.rx_id = 0x7E9
    report.generation = 1
    report.session_asked = 3
    report.session = 1
    report.session_state = c.ECUIO_SESSION_STATE_REFUSED
    report.session_nrc = 0x12
    report.session_entries = 2
    report.session_lost = 1
    with havne.Session("mock://demo") as s:
        monkeypatch.setattr(s, "support", lambda channel=0: report)
        state = s.session_state(0)
        assert state == ("0x7E9", "03", "01", "refused", "12", 2, 1)
        report.session_state = c.ECUIO_SESSION_STATE_ABANDONED
        assert s.session_state(0).state == "abandoned" and s.session_state(0).nrc == "12"
        report.session_state = c.ECUIO_SESSION_STATE_ENTERED
        report.session = 3
        entered = s.session_state(0)
        assert entered.state == "entered" and entered.session == "03" and entered.nrc is None

def test_a_live_session_holds_the_host_awake_until_released():
    with elm327_emulator() as address:
        with havne.Session(address) as s:
            try:
                s.keep_awake(why="test_session")
            except havne.Error as e:
                assert e.name == "NOT_IMPLEMENTED"
                pytest.skip("no hold on this host: " + e.detail)
            assert s.awake is True
            s.keep_awake(False)
            assert s.awake is False

def shadowed_file(signal_name):
    return ('{"havne_signals": 1, "name": "Shadow", "source": {"name": "t"}, '
            '"ecus": [{"id": "pcm", "rx": "7E8", "session": "extended"}], '
            '"signals": [{"key": "a", "name": "' + signal_name + '", "ecu": "pcm", "read": '
            '{"service": "22", "number": "1E1C"}, "field": {"byte": 0, "bits": 16}}]}')

def test_a_session_decodes_with_its_own_file_not_a_later_one_of_the_same_profile():
    first = havne.SignalFile(shadowed_file("First"))
    later = havne.SignalFile(shadowed_file("Later"))
    assert first.profile == later.profile
    with havne.Session("mock://py", signals=first) as s:
        assert "First" in [n for n, _ in s.signals.values()]
        assert "Later" not in [n for n, _ in s.signals.values()]
    with havne.Session("mock://py", signals=later) as s:
        assert "Later" in [n for n, _ in s.signals.values()]

def press_in_close(monkeypatch):
    real = lib.ecuio_session_close

    def press(handle):
        rc = real(handle)
        signal.raise_signal(signal.SIGINT)
        return rc

    monkeypatch.setattr(lib, "ecuio_session_close", press)

def test_a_ctrl_c_in_the_close_leaves_no_step_undone_and_is_raised_after(tmp_path, monkeypatch):
    s = havne.Session("mock://py")
    values = s.values()
    rec = s.record(tmp_path)
    destroys = counted(monkeypatch, "ecuio_session_destroy")
    closes = counted(monkeypatch, "ecuio_recorder_close")
    press_in_close(monkeypatch)
    with pytest.raises(KeyboardInterrupt):
        s.close()
    assert len(destroys) == 1 and len(closes) == 1
    assert values.ended and rec.close() is None
    s.close()

def test_a_recorder_that_fails_to_close_drops_neither_the_rest_nor_the_ctrl_c(tmp_path,
                                                                             monkeypatch):
    def refused(*_):
        return c.ECUIO_ERR_INVALID_ARGUMENT

    for pressed in (False, True):
        s = havne.Session("mock://py")
        values = s.values()
        first = s.record(tmp_path / f"first{pressed}")
        first.close()
        s.record(tmp_path / f"second{pressed}")
        destroys = counted(monkeypatch, "ecuio_session_destroy")
        closes = counted(monkeypatch, "ecuio_recorder_close")
        monkeypatch.setattr(lib, "ecuio_recorder_get_state", refused)
        if pressed:
            press_in_close(monkeypatch)
        with pytest.raises(KeyboardInterrupt if pressed else havne.Error) as raised:
            s.close()
        if pressed:
            assert isinstance(raised.value.__cause__, havne.Error)
        assert len(destroys) == 1 and len(closes) == 1 and values.ended
        monkeypatch.undo()

def test_a_closed_session_refuses_a_recording_before_it_makes_a_folder(tmp_path):
    s = havne.Session("mock://py")
    s.close()
    with pytest.raises(ValueError, match="closed"):
        s.record(tmp_path / "rec")
    assert os.listdir(tmp_path) == []

def test_a_file_is_read_to_cores_bound_and_one_byte_past_no_further(tmp_path, monkeypatch):
    signals_module = sys.modules["havne.signals"]
    reads, real_open = [], open

    class Spy:
        def __init__(self, f):
            self.f = f

        def __enter__(self):
            return self

        def __exit__(self, *_):
            self.f.close()

        def read(self, n=-1):
            data = self.f.read(n)
            reads.append(len(data))
            return data

    monkeypatch.setattr(signals_module, "open",
                        lambda path, mode="r": Spy(real_open(path, mode)), raising=False)
    big = tmp_path / "big.json"
    big.write_bytes(b" " * (c.ECUIO_SIGNAL_FILE_MAX_BYTES + 5000))
    with pytest.raises(havne.Error):
        havne.SignalFile(path=str(big))
    folder = tmp_path / "plugin"
    folder.mkdir()
    (folder / "manifest.json").write_bytes(b" " * (c.ECUIO_PLUGIN_MANIFEST_MAX + 5000))
    with pytest.raises(havne.Error):
        havne.Plugin(str(folder))
    assert reads == [c.ECUIO_SIGNAL_FILE_MAX_BYTES + 1, c.ECUIO_PLUGIN_MANIFEST_MAX + 1]
