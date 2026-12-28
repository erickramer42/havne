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

def test_a_signals_description_is_read_by_its_key():
    f = havne.SignalFile(
        '{"havne_signals": 1, "name": "Told", "source": {"name": "t"},'
        ' "ecus": [{"id": "pcm", "rx": "7E8"}], "signals": ['
        '{"key": "gear", "name": "Gear", "ecu": "pcm", "read": {"service": "22",'
        ' "number": "D100"}, "field": {"byte": 0}, "description": "The gear the box is in"},'
        '{"key": "oil", "name": "Oil", "ecu": "pcm", "read": {"service": "22",'
        ' "number": "D101"}, "field": {"byte": 0}}]}')
    assert f.description("gear") == "The gear the box is in"
    assert f.description("oil") == "" and f.description("none") == ""

def test_a_refused_file_says_where_and_what_to_fix():
    with pytest.raises(havne.Error) as e:
        havne.SignalFile('{"havne_signals": 1,\n "name": 7}')
    assert e.value.name == "INVALID_ARGUMENT"
    assert "line 2" in e.value.detail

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
