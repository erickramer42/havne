import csv
import math
import os

import pytest

import havne
from conftest import ROOT, Asks, cli, meets_the_cancel

RECORDINGS = os.path.join(ROOT, "tests", "fixtures", "recording")
PULL = os.path.join(RECORDINGS, "pull-early")
CRUISE = os.path.join(RECORDINGS, "cruise")
TWICE = os.path.join(RECORDINGS, "pull-twice")

def test_the_cruises_are_found_with_cores_rules_and_the_callers():
    with havne.Recording(CRUISE) as r:
        found = r.stretches("cruises")
        assert [(s.kind, s.signal, s.from_us, s.to_us) for s in found] == [
            ("cruise", "Vehicle Speed", 0, 11_901_000),
            ("cruise", "Vehicle Speed", 12_000_000, 24_901_000)]
        assert all(s.flags == 0 for s in found)
        assert math.isclose(found[0].start, 80.4, rel_tol=1e-12)
        assert found[0].start == found[0].end, "a cruise's mean in both"

        assert [s.from_us for s in r.stretches("cruises", cruise_floor=82.0)] == [12_000_000]
        assert r.stretches("cruises", cruise_hold_us=15_000_000) == []

        cut = r.stretches("all", 0, 23_000_000)
        assert [s.to_us for s in cut] == [11_901_000, 23_000_000]
        assert cut[1].flags == havne.c.ECUIO_RECORDING_STRETCH_CUT_END

        named = r.stretches(roles={"speed": "Vehicle Speed", "throttle": "Throttle"})
        assert named == found
        assert r.stretches("pulls") == [], "22 % throttle is no pull"

def test_the_pulls_are_the_ones_havne_cli_lists():
    lines = cli("view", TWICE, "--stretches", "pulls", "--columns", 1)
    listed = [(x["from_us"], x["to_us"], x["start"], x["end"], x["signal"])
              for x in lines if x["type"] == "stretch"]
    with havne.Recording(TWICE) as r:
        assert listed == [(s.from_us, s.to_us, s.start, s.end, s.signal)
                          for s in r.stretches("pulls")]
        assert len(listed) == 2
        lines = cli("view", TWICE, "--stretches", "pulls", "--columns", 1,
                    "--stretch-level", "pull-rise=100", "--stretch-level", "pull-gap=0.9")
        assert [x["from_us"] for x in lines if x["type"] == "stretch"] == [
            s.from_us for s in r.stretches("pulls", pull_min_rise=100.0, pull_gap_us=900_000)]
        assert len([x for x in lines if x["type"] == "stretch"]) == 4
    lines = cli("view", TWICE, "--align-on", "pull:2", "--stretch-level", "pull-rise=100",
                "--columns", 1)
    (align,) = [x for x in lines if x["type"] == "align"]
    assert (align["found"], align["host_us"]) == (True, 18_002_000)

def test_what_core_cant_answer_is_refused():
    with havne.Recording(PULL) as r:
        for call in (lambda: r.stats(["RPM"], 5_000_000, 5_000_000),
                     lambda: r.stretches(pull_level=-1.0),
                     lambda: r.stretches(pull_min_rise=-1.0),
                     lambda: r.stretches(pull_min_gain=math.nan),
                     lambda: r.stretches(roles={"throttle": "VIN"})):
            with pytest.raises(havne.Error) as e:
                call()
            assert e.value.name == "INVALID_ARGUMENT"
        with pytest.raises(KeyError):
            r.stats(["Boost"], 0, 1_000_000)
        for call in (lambda: r.role_signal("brake"), lambda: r.stretches("pull"),
                     lambda: r.stretches(roles={"brake": "RPM"})):
            with pytest.raises(ValueError):
                call()
        with pytest.raises(TypeError):
            r.stretches(pull_speed=1.0)

def stretches(r, cancel):
    return r.stretches(cancel=cancel)

def threshold(r, cancel):
    return r.find_threshold("RPM", 1e9, cancel=cancel)

def marker(r, cancel):
    return r.find_marker("no such marker", cancel=cancel)

def r_seconds(folder):
    with havne.Recording(folder) as r:
        return -(-r.info.duration_us // 1_000_000)

SEARCHES = [(stretches, 3, 0), (threshold, 1, 1), (marker, 1, 1)]
IDS = ["stretches", "threshold", "marker"]

@pytest.mark.parametrize("search,at,whole", SEARCHES, ids=IDS)
def test_a_cancel_that_never_stops_a_search_gives_the_same_answer(search, at, whole):
    asks = Asks()
    with havne.Recording(PULL) as r:
        assert search(r, asks) == search(r, None)
    if search is stretches:
        assert asks.asked == 2 * (1 + r_seconds(PULL)), "once a second a pass"
    else:
        assert asks.asked >= whole

@pytest.mark.parametrize("search,at,whole", SEARCHES, ids=IDS)
def test_a_stop_an_exception_or_a_ctrl_c_ends_a_search_at_its_ask(search, at, whole):
    with havne.Recording(PULL) as r:
        asks = Asks(at)
        with pytest.raises(havne.Error) as e:
            search(r, asks)
        assert e.value.status == havne.c.ECUIO_ERR_CANCELED
        assert "canceled" in e.value.detail
        assert asks.asked == at, "it asked no further"
        search(r, None)  # the reader still answers
        meets_the_cancel(lambda cancel, name: search(r, cancel), at)
