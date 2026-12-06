import json
import os

import pytest

import havne

from conftest import REPLAY, SIGNALS, replay_uri

def test_a_signal_file_decodes_a_session():
    extras = havne.SignalFile(path=os.path.join(SIGNALS, "extras.json"))
    assert extras.profile.startswith("user.") and extras.extends == "obd2"
    with havne.Session(replay_uri("?speed=max"), signals=extras) as s:
        assert "profile=" + extras.profile in s.uri
        values = s.values(capacity=havne.c.ECUIO_QUEUE_MAX_VALUES)
        s.start()
        got = list(values)
    rpm = {v.timestamp_us: v.value for v in got if v.name == "RPM"}
    krpm = [v for v in got if v.name == "RPM in Thousands"]
    assert krpm, "the computed signal"
    assert max(v.value for v in krpm) == pytest.approx(1.26125)
    road = [v for v in got if v.name == "Road Speed"]
    assert road and road[0].unit == "km/h"
    assert len(rpm) > 0
    with open(os.path.join(SIGNALS, "extras.json"), encoding="utf-8") as f:
        assert havne.SignalFile(f.read()).name == "Desk extras"

def test_a_refused_file_says_where_and_what_to_fix():
    with pytest.raises(havne.Error) as e:
        havne.SignalFile('{"havne_signals": 1,\n "name": 7}')
    assert e.value.name == "INVALID_ARGUMENT"
    assert "line 2" in e.value.detail
    with open(os.path.join(SIGNALS, "call-in-format-1.json"), encoding="utf-8") as f:
        text = f.read()
    with pytest.raises(havne.Error, match='needs "havne_signals": 2'):
        havne.SignalFile(text)
    havne.SignalFile(text.replace('"havne_signals": 1', '"havne_signals": 2'))
    with open(os.path.join(SIGNALS, "gauges.json"), encoding="utf-8") as f:
        text = f.read().replace('"min": 40, "max": 130, "warn_high": 110',
                                '"min": 300, "max": 400')
    with pytest.raises(havne.Error, match="another unit"):
        havne.SignalFile(text)

def test_a_recording_opens_through_the_file_it_is_given():
    path = os.path.join(SIGNALS, "extras.json")
    first = havne.SignalFile(path=path)
    with open(path, encoding="utf-8") as f:
        later = havne.SignalFile(f.read().replace("RPM in Thousands", "RPM in Kilos"))
    assert later.profile == first.profile
    with havne.Recording(REPLAY, signals=first) as r:
        names = [s.name for s in r.signals]
        road = r.signal("Road Speed")
        assert road.key == "road_speed" and r.signal("road_speed") == road
        assert r.signal("RPM").key == "7E8:410C:2.0:16"
    assert "RPM in Thousands" in names and "RPM in Kilos" not in names
    with havne.Recording(REPLAY, signals=later) as r:
        assert "RPM in Kilos" in [s.name for s in r.signals]

def test_a_session_s_recording_holds_its_signal_file(tmp_path):
    extras = havne.SignalFile(path=os.path.join(SIGNALS, "extras.json"))
    with havne.Session(replay_uri("?speed=max"), signals=extras) as s:
        rec = s.record(tmp_path)
        values = s.values()
        s.start()
        for _ in values:
            pass
        folder = rec.folder
    with open(os.path.join(folder, "signals.json"), "rb") as f:
        with open(os.path.join(SIGNALS, "extras.json"), "rb") as g:
            assert f.read() == g.read()
