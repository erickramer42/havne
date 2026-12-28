import ctypes
import hashlib
import json
import os
import shutil
import subprocess
import threading
import time

import pytest

import havne
from havne._core import lib

from conftest import FINDINGS, REPLAY, ROOT, counted, havne_cli, replay_uri

CONDITIONS = os.path.join(ROOT, "tests", "fixtures", "conditions")
EXAMPLE = os.path.join(CONDITIONS, "example.json")

def test_the_example_reads_field_for_field():
    s = havne.ConditionSet(path=EXAMPLE)
    assert s.name == "Daily driver"
    assert s.checks == havne.Checks(1000000, 10.0, 2000000)
    assert [c.key for c in s.conditions] == ["coolant_high", "pull", "link_fault",
                                             "module_slow"]
    hot, pull, link, slow = s.conditions
    assert hot == havne.Condition(
        "coolant_high", "Coolant high", True, "all",
        (havne.Term("signal", ("obd2.coolant",), "°C", "above", 110.0, 105.0, 10000000),),
        2000000, 0, havne.Alert("danger", True, True), None, True)
    assert pull.terms == (
        havne.Term("signal", ("obd2.throttle",), "%", "above", 80.0, 70.0, None),
        havne.Term("signal", ("id:1001", "id:7003"), "RPM", "above", 2500.0, None, None))
    assert pull.for_us == 500000 and pull.alert is None
    assert pull.record == havne.Record(5000000, 5000000) and pull.mark
    assert link.terms == (havne.Term("link", (), None, "not_ok", None, None, None),)
    assert link.record == havne.Record(10000000, 10000000) and not link.mark
    assert slow.terms == (havne.Term("check", (), None, "rate_drop", None, None, None),)
    assert slow.alert == havne.Alert("warning", False, True)
    assert repr(s) == "ConditionSet('Daily driver', 4 conditions)"
    with open(EXAMPLE, "rb") as f:
        data = f.read()
    assert havne.ConditionSet.load(data).conditions == s.conditions
    assert havne.ConditionSet(data.decode("utf-8")).conditions == s.conditions
    with pytest.raises(ValueError):
        havne.ConditionSet()
    with pytest.raises(ValueError):
        havne.ConditionSet("{}", path=EXAMPLE)
    left_out = havne.ConditionSet(
        '{"havne_conditions":1,"conditions":[{"key":"c","name":"C","enabled":false,'
        '"when":{"any":[{"signal":["key:gear"],"differs":2}]},"record":{}}]}')
    assert left_out.name == "" and left_out.checks == havne.Checks(None, None, None)
    c, = left_out.conditions
    assert not c.enabled and c.join == "any" and c.alert is None and not c.mark
    assert c.record == havne.Record(0, 0)
    assert c.terms == (havne.Term("signal", ("key:gear",), None, "differs", 2.0, None, None),)
    assert havne.ConditionSet('{"havne_conditions":1,"conditions":[]}').conditions == []
    with pytest.raises(havne.Error) as e:
        havne.ConditionSet(path=os.path.join(CONDITIONS, "refused.json"))
    assert e.value.name == "INVALID_ARGUMENT"
    assert e.value.detail == ("line 10, column 17: unknown key 'abov' in condition "
                              "'pull''s when")
    with pytest.raises(havne.Error) as e:
        havne.ConditionSet("")
    assert e.value.name == "INVALID_ARGUMENT" and "line 1" in e.value.detail

def test_the_example_resolves_against_a_profile():
    s = havne.ConditionSet(path=EXAMPLE)
    mock = s.resolve("mock")
    assert mock[0] == havne.Binding(False, "no_signal", 0, (None,))
    assert mock[1] == havne.Binding(False, "no_signal", 0,
                                    (None, havne.Resolved("id:1001", 1001)))
    assert mock[2].available and mock[3].available
    for none in (s.resolve(), s.resolve("raw")):
        assert [b.why for b in none] == ["no_signal", "no_signal", None, None]
    with pytest.raises(havne.Error) as e:
        s.resolve("obd3")
    assert e.value.name == "UNKNOWN_PROFILE"

REPLAY_SET = os.path.join(CONDITIONS, "replay.json")

def test_a_replay_fires_its_conditions_as_havne_cli_says():
    with havne.Session(replay_uri("?profile=obd2&speed=max")) as s:
        events = s.conditions(capacity=havne.c.ECUIO_QUEUE_MAX_CONDITIONS)
        s.set_conditions(havne.ConditionSet(path=REPLAY_SET))
        before = s.condition_states()
        s.start()
        got = list(events)
        after = s.condition_states()
    assert events.ended == "stream ended" and events.dropped == 0
    assert [(b.key, b.state, b.stale, b.available, b.why) for b in before] == [
        ("running", "off", True, True, None), ("turning", "off", True, True, None),
        ("rpm_fresh", "off", True, True, None), ("link", "off", False, False, "no_link")]
    assert all(b.generation == 1 and b.fired == 0 for b in before)
    fired = [e for e in got if e.fired]
    by_key = {a.key: a for a in after}
    assert by_key["running"].fired == sum(1 for e in fired if e.key == "running") > 0
    assert by_key["running"].since_us == [e for e in got if e.key == "running"][-1].timestamp_us

    cli = havne_cli()
    out = subprocess.run([cli, "stream", replay_uri("?profile=obd2&speed=max"),
                          "--conditions", REPLAY_SET],
                         capture_output=True, check=True, timeout=120).stdout
    lines = [json.loads(line) for line in out.decode("utf-8").splitlines()]
    said = [(r["t_us"], r["key"], r["state"], r["fired"], r["stale"], r["value"], r["term"])
            for r in lines if r["type"] == "condition"]
    assert said == [tuple(e)[:7] for e in got]
    listed = next(r for r in lines if r["type"] == "conditions")
    assert [(c["key"], c["available"], c["why"]) for c in listed["conditions"]] == [
        (b.key, b.available, b.why) for b in before]

def test_a_set_judged_over_a_recording_gives_the_replays_events(tmp_path):
    judged = havne.ConditionSet(path=REPLAY_SET)
    got = judged.evaluate_recording(REPLAY, "obd2")
    assert got and all(e.generation == 0 and e.key != "link" for e in got)
    assert sum(1 for e in got if e.fired and e.key == "running") > 0
    with havne.Session(replay_uri("?profile=obd2&speed=max")) as s:
        events = s.conditions(capacity=havne.c.ECUIO_QUEUE_MAX_CONDITIONS)
        s.set_conditions(havne.ConditionSet(path=REPLAY_SET))
        s.start()
        replayed = [tuple(e)[1:7] for e in events]
    assert replayed == [tuple(e)[1:7] for e in got]

    out = subprocess.run([havne_cli(), "info", REPLAY, "--conditions", REPLAY_SET,
                          "--profile", "obd2"],
                         capture_output=True, check=True, timeout=120).stdout
    lines = [json.loads(line) for line in out.decode("utf-8").splitlines()]
    said = [(r["t_us"], r["key"], r["state"], r["fired"], r["stale"], r["value"], r["term"])
            for r in lines if r["type"] == "evaluated"]
    assert said == [tuple(e)[:7] for e in got]
    total = next(r for r in lines if r["type"] == "evaluation")
    assert (total["status"], total["events"], total["fired"]) == (
        "success", len(got), sum(1 for e in got if e.fired))
    assert total["rows"] > 0 and total["decoded"] == "obd2"
    bare = subprocess.run([havne_cli(), "info", REPLAY, "--conditions", REPLAY_SET],
                          capture_output=True, check=True, timeout=120).stdout
    unread = next(json.loads(line) for line in bare.decode("utf-8").splitlines()
                  if '"evaluation"' in line)
    assert (unread["decoded"], unread["events"]) == (None, 0), "its events.log names no profile"
    assert "--profile" in unread["why"]

    with pytest.raises(havne.Error):
        judged.evaluate_recording(str(tmp_path / "none"), "obd2")
    with pytest.raises(ValueError):
        judged.evaluate_recording(REPLAY, None)
    judged.close()
    with pytest.raises(ValueError):
        judged.evaluate_recording(REPLAY, "obd2")

def test_each_attach_is_a_generation_with_its_own_keys():
    with havne.Session("mock://conditions") as s:
        assert s.condition_states() == []
        s.set_conditions(havne.ConditionSet(path=REPLAY_SET))
        first = s.condition_states()
        assert [c.key for c in first] == ["running", "turning", "rpm_fresh", "link"]
        assert [c.why for c in first] == [None, "no_signal", "no_signal", "no_link"]
        assert first[0].generation == 1
        s.set_conditions(None)
        assert s.condition_states() == []
        s.set_conditions(havne.ConditionSet(
            '{"havne_conditions":1,"conditions":[{"key":"idle","name":"Idle",'
            '"when":{"signal":["id:1001"],"unit":"RPM","below":500}}]}'))
        third, = s.condition_states()
        assert (third.key, third.generation, third.available) == ("idle", 3, True)
        closed = havne.ConditionSet(path=REPLAY_SET)
        closed.close()
        with pytest.raises(ValueError):
            s.set_conditions(closed)
        assert s.condition_states()[0].generation == 3, "a refused attach changes nothing"

def test_an_attach_is_refused_while_a_recording_is_open(tmp_path):
    with havne.Session("mock://conditions") as s:
        s.set_conditions(havne.ConditionSet(path=REPLAY_SET))
        recorder = s.record(str(tmp_path))
        with pytest.raises(havne.Error) as e:
            s.set_conditions(None)
        assert e.value.name == "IN_USE" and "recording" in e.value.detail
        assert len(s.condition_states()) == 4
        assert list(s._condition_keys) == [1], "a refused attach leaves no keys"
        recorder.close()
        s.set_conditions(None)
        assert s.condition_states() == []

ONE = ('{"havne_conditions":1,"conditions":[{"key":"%s","name":"One",'
       '"when":{"signal":["id:1001"],"unit":"RPM","below":500}}]}')

def test_an_attachs_keys_are_in_place_before_core_can_judge(monkeypatch):
    from havne._core import lib

    real = lib.ecuio_session_set_conditions
    seen = []
    with havne.Session("mock://conditions") as s:
        def attach(*args):
            seen.append(dict(s._condition_keys))
            return real(*args)

        monkeypatch.setattr(lib, "ecuio_session_set_conditions", attach)
        s.set_conditions(havne.ConditionSet(ONE % "first"))
        s.set_conditions(havne.ConditionSet(ONE % "second"))
    assert seen == [{1: ("first",)}, {1: ("first",), 2: ("second",)}]

def test_an_interrupt_after_core_attached_keeps_the_attach(monkeypatch):
    import havne.session

    real = havne.session.check

    def check(rc, call):
        if call == "ecuio_session_set_conditions" and rc == 0:
            raise KeyboardInterrupt
        return real(rc, call)

    with havne.Session("mock://conditions") as s:
        monkeypatch.setattr(havne.session, "check", check)
        with pytest.raises(KeyboardInterrupt):
            s.set_conditions(havne.ConditionSet(ONE % "first"))
        monkeypatch.setattr(havne.session, "check", real)
        state, = s.condition_states()
        assert (state.key, state.generation) == ("first", 1)
        s.set_conditions(havne.ConditionSet(ONE % "second"))
        state, = s.condition_states()
        assert (state.key, state.generation) == ("second", 2)

RECORDED = os.path.join(ROOT, "tests", "fixtures", "recording", "conditions")

def cond_lines(folder):
    out = []
    with open(os.path.join(folder, "events.log"), encoding="utf-8") as f:
        for line in f:
            if "  cond  " not in line:
                continue
            key, state, flags, value, term, host_us, t_us = (
                line.rstrip("\n").split("  cond  ", 1)[1].split(","))
            words = flags.split()
            out.append((int(host_us), int(t_us), key, state, "fired" in words,
                        "stale" in words, "held" in words, float(value), int(term)))
    return out

def test_a_recordings_set_and_events_are_read():
    with havne.Recording(RECORDED) as r:
        with open(os.path.join(RECORDED, "conditions.json"), "rb") as f:
            copy = f.read()
        assert r.conditions == havne.RecordedConditions(
            hashlib.sha256(copy).hexdigest(), True, True, 7, 0, False, 0)
        events = r.condition_events()
        assert [tuple(ev) for ev in events] == cond_lines(RECORDED)
        assert events[2] == havne.RecordedConditionEvent(
            7251000, 7250000, "coolant_high", "on", True, False, False, 111.0, 0)
        assert events[-1].stale and not events[-1].fired
        loaded = r.condition_set()
    assert (loaded.name, [c.key for c in loaded.conditions]) == (
        "Fixture", ["coolant_high", "rpm_high"])

    cli = havne_cli()
    out = subprocess.run([cli, "view", RECORDED, "--columns", "3"], capture_output=True,
                         check=True, timeout=120).stdout
    lines = [json.loads(line) for line in out.decode("utf-8").splitlines()]
    said = [(r["host_us"], r["t_us"], r["key"], r["state"], r["fired"], r["stale"], r["held"],
             r["value"], r["term"]) for r in lines if r["type"] == "condition"]
    assert said == [tuple(ev) for ev in events]

def test_a_copy_that_changed_or_went_is_refused_and_none_is_none(tmp_path):
    changed = tmp_path / "changed"
    shutil.copytree(RECORDED, changed)
    with open(changed / "conditions.json", "ab") as f:
        f.write(b" ")
    with havne.Recording(changed) as r:
        assert (r.conditions.present, r.conditions.matches) == (True, False)
        with pytest.raises(ValueError, match="doesn't match its hash"):
            r.condition_set()
        assert len(r.condition_events()) == 7, "the events are read all the same"
    os.remove(changed / "conditions.json")
    with havne.Recording(changed) as r:
        assert r.conditions.sha256 is not None and not r.conditions.present
        with pytest.raises(ValueError, match="is missing"):
            r.condition_set()

    with havne.Recording(FINDINGS) as r:
        assert r.conditions == havne.RecordedConditions(None, False, False, 0, 0, False, 0)
        assert r.condition_events() == []
        assert r.condition_set() is None
    folder = copy_with_conditions(tmp_path, "refused", b'{"havne_conditions": 2}')
    with havne.Recording(folder) as r:
        assert (r.conditions.present, r.conditions.matches) == (True, True)
        with pytest.raises(havne.Error) as raised:
            r.condition_set()
    assert not isinstance(raised.value, ValueError)
    folder = copy_with_conditions(
        tmp_path, "long", b" " * (havne.c.ECUIO_CONDITION_FILE_MAX_BYTES + 1))
    with havne.Recording(folder) as r:
        with pytest.raises(ValueError, match="longer than a set of conditions can be"):
            r.condition_set()

def copy_with_conditions(tmp_path, name, data):
    folder = tmp_path / name
    shutil.copytree(RECORDED, folder)
    old = hashlib.sha256((folder / "conditions.json").read_bytes()).hexdigest()
    (folder / "conditions.json").write_bytes(data)
    log = folder / "events.log"
    text = log.read_bytes().decode("utf-8")
    assert text.count(old) == 1
    log.write_bytes(text.replace(old, hashlib.sha256(data).hexdigest()).encode("utf-8"))
    return folder

def test_a_recorders_state_is_cores(tmp_path, monkeypatch):
    with havne.Session("mock://conditions") as s:
        recorder = s.record(str(tmp_path))

        def failed(_r, out):
            st = out._obj
            st.state = havne.c.ECUIO_RECORDING_FAILED
            st.frame_rows, st.value_rows, st.records_dropped = 5, 6, 7
            st.notes_dropped, st.conditions_lost = 8, 9
            st.reason = b"the disk is full"
            return 0

        monkeypatch.setattr(lib, "ecuio_recorder_get_state", failed)
        assert recorder.state() == havne.RecorderState(
            "failed", 5, 6, 7, 8, "the disk is full", 9)
        monkeypatch.undo()
        assert recorder.state() == havne.RecorderState("active", 0, 0, 0, 0, None, 0)
        closed = recorder.close("done")
        assert closed.state == "active"
        assert recorder.state() == closed, "the state the close read"
        assert recorder.close() is None
    with havne.Session("mock://conditions") as s:
        recorder = s.record(str(tmp_path / "second"))
        folder = recorder.folder
        monkeypatch.setattr(lib, "ecuio_recorder_get_state",
                            lambda _r, _out: havne.c.ECUIO_ERR_INVALID_ARGUMENT)
        closes = counted(monkeypatch, "ecuio_recorder_close")
        with pytest.raises(havne.Error):
            recorder.close("done")
        assert len(closes) == 1
        assert recorder.close() is None and recorder.state() is None
    with open(os.path.join(folder, "events.log"), encoding="utf-8") as f:
        assert "  end  done" in f.read()

def poll_while_closed(recorder):
    reads, failed, stop, started = [], [], threading.Event(), threading.Event()

    def poll():
        try:
            while not stop.is_set():
                reads.append(recorder.state())
                started.set()
            reads.append(recorder.state())
        except Exception as err:  # noqa: BLE001 (reported by the case)
            failed.append(err)
            started.set()

    t = threading.Thread(target=poll)
    t.start()
    assert started.wait(10)
    closed = recorder.close()
    stop.set()
    t.join(10)
    assert not t.is_alive()
    return reads, failed, closed

def test_a_close_waits_for_a_state_read_under_way(tmp_path, monkeypatch):
    real_state, real_close = lib.ecuio_recorder_get_state, lib.ecuio_recorder_close
    freed, met_freed = set(), []

    def handle(r):
        return ctypes.cast(r, ctypes.c_void_p).value

    def slow_state(r, out):
        time.sleep(0.05)
        if handle(r) in freed:
            met_freed.append(handle(r))
            return havne.c.ECUIO_ERR_INVALID_ARGUMENT
        return real_state(r, out)

    def close(r, why):
        freed.add(handle(r))
        return real_close(r, why)

    monkeypatch.setattr(lib, "ecuio_recorder_get_state", slow_state)
    monkeypatch.setattr(lib, "ecuio_recorder_close", close)
    for run in range(5):
        with havne.Session("mock://conditions") as s:
            reads, failed, closed = poll_while_closed(s.record(str(tmp_path / str(run))))
        freed.clear()
        assert (met_freed, failed) == ([], [])
        assert reads[-1] == closed

ARMED = ('{"havne_conditions":1,"conditions":[{"key":"high","name":"High",'
         '"when":{"signal":["obd2.rpm"],"unit":"RPM","above":1000},'
         '"record":{"before":2,"after":1}}]}')

def _windows(root):
    out = []
    for name in sorted(os.listdir(root)):
        with open(os.path.join(root, name, "frames.csv"), encoding="utf-8") as f:
            rows = f.read().splitlines()[1:]
        out.append([int(r.split(",")[1]) for r in rows])
    return out

def test_an_armed_recorder_writes_havne_clis_windows(tmp_path):
    root = tmp_path / "py"
    with havne.Session(replay_uri("?profile=obd2&speed=max")) as s:
        events = s.conditions(capacity=havne.c.ECUIO_QUEUE_MAX_CONDITIONS)
        s.set_conditions(havne.ConditionSet(ARMED))
        r = s.record(str(root), armed=True)
        assert r.state().state == "armed" and r.folder == ""
        s.start()
        got = [e for e in events if e.key == "high"]
    state = r.state()
    fired = [e for e in got if e.fired]
    assert state.windows == len(fired) == 2
    assert state.frame_rows + state.frames_passed == 7074
    windows = _windows(root)

    cli = havne_cli()
    sets = tmp_path / "armed.json"
    sets.write_text(ARMED, encoding="utf-8")
    out = subprocess.run([cli, "log", replay_uri("?profile=obd2&speed=max"),
                          str(tmp_path / "cli"), "--conditions", str(sets), "--armed"],
                         capture_output=True, check=True, timeout=120).stdout
    lines = [json.loads(line) for line in out.decode("utf-8").splitlines()]
    assert lines[-1]["windows"] == 2
    assert _windows(tmp_path / "cli") == windows

def test_a_replays_frames_check_is_havne_clis_anomaly_lines():
    uri = "replay://" + FINDINGS.replace("\\", "/") + "?speed=max"
    with havne.Session(uri) as s:
        found = s.checks(capacity=1024)
        s.set_checks()
        s.start()
        got = list(found)
        summary = s.check_summary()
    assert found.dropped == 0 and summary.frames == 509
    settled = [(f.kind, f.arbitration_id) for f in got if not f.open]
    for kind, rx in (("rate_drop", 0x3E9), ("late_id", 0x4F0)):
        assert (kind, rx) in settled
    assert all(kind != "isotp" for kind, _ in settled)

    cli = havne_cli()
    out = subprocess.run([cli, "stream", uri, "--anomalies"],
                         capture_output=True, check=True, timeout=120).stdout
    lines = [json.loads(line) for line in out.decode("utf-8").splitlines()]
    said = [(r["at_us"], r["length_us"], r["count"], r["open"])
            for r in lines if r["type"] == "anomaly"]
    assert said == [(f.at_us, f.length_us, f.count, f.open) for f in got]
    assert lines[-1]["anomalies_dropped"] == 0
