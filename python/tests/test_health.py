import datetime
import json
import os

import pytest

import havne
from conftest import FINDINGS, Asks, cli, line_of, meets_the_cancel, nothing_made, partials, replay_uri
from havne import health

NO_SUCH = "no-such-baseline"

def utc_us_of(path):
    with open(path, encoding="utf-8") as f:
        body = f.read()
    if body.startswith("{"):
        word = json.loads(body)["utc"]
    else:
        word = next(x for x in body.splitlines() if x.startswith("Time: "))[len("Time: "):]
    when = datetime.datetime.strptime(word, "%Y-%m-%dT%H:%M:%SZ").replace(
        tzinfo=datetime.timezone.utc)
    return int(when.timestamp()) * 1_000_000

def cli_report(tmp_path, folder, fmt, *args):
    out = tmp_path / f"cli.{fmt}"
    line = line_of(cli("health", folder, out, "--format", fmt, *args), "health")
    return out, line

def python_like(tmp_path, folder, fmt, cli_out, **kw):
    return havne.health_report(folder, tmp_path / f"py.{fmt}", fmt,
                               utc_us=utc_us_of(cli_out), **kw)

def same_counts(got, line):
    assert (got.format, got.source) == (line["format"], line["source"])
    assert (got.ecus, got.codes, got.values, got.since_cleared) == \
        (line["ecus"], line["codes"], line["values"], line["since_cleared"])
    assert got.left_out.identification == line["left_out"]["identification"]
    assert got.left_out[1:] == (0,) * 5
    assert got.vin_decoded == line["vin_decoded"]
    assert {None: "none", True: "read", False: "unread"}[got.baseline_read] == line["baseline"]
    assert got.settled is None

@pytest.mark.parametrize("fmt", ["json", "text"])
def test_a_recordings_report_is_the_clis_in_both_formats(tmp_path, health_car, fmt):
    out, line = cli_report(tmp_path, health_car, fmt)
    got = python_like(tmp_path, health_car, fmt, out)
    assert (tmp_path / f"py.{fmt}").read_bytes() == out.read_bytes()
    same_counts(got, line)
    assert isinstance(got, havne.HealthReport) and isinstance(got.left_out, havne.LeftOut)
    assert got.path == str(tmp_path / f"py.{fmt}") and got.settled is None
    assert got.ecus == 1 and got.codes == 1 and got.vin_decoded and got.values >= 1
    assert got.left_out.identification >= 1
    body = (tmp_path / f"py.{fmt}").read_text(encoding="utf-8")
    for leak in ("ZZZFAKE", health_car, os.path.basename(health_car), "Daily driver"):
        assert leak not in body and leak not in repr(got)

def test_core_refuses_what_it_refuses_and_leaves_what_was_there(tmp_path, health_car):
    out = tmp_path / "taken.json"
    out.write_text("mine", encoding="utf-8")
    with pytest.raises(havne.Error) as e:
        havne.health_report(health_car, out, "json")
    assert e.value.status == havne.c.ECUIO_ERR_LOAD_FAILED and "exists" in e.value.detail
    assert e.value.call == "ecuio_health_export_with" and not isinstance(e.value, havne.CheckFailed)
    assert out.read_text(encoding="utf-8") == "mine" and not partials(tmp_path, "taken.json")
    with pytest.raises(havne.Error) as e:
        havne.health_report(tmp_path / "nowhere", tmp_path / "n.json", "json")
    assert e.value.status == havne.c.ECUIO_ERR_LOAD_FAILED
    assert nothing_made(tmp_path, "n.json")
    with pytest.raises(havne.Error):
        havne.health_report(health_car, tmp_path / "late.json", "json", from_us=10 ** 12)
    assert nothing_made(tmp_path, "late.json")

@pytest.mark.parametrize("failed, word", [(1, "identification"), (2, "unattributable"),
                                          (3, "text_values"), (4, "activity"),
                                          (5, "vin_shaped"), (9, "unknown")])
def test_a_failed_check_is_check_failed_with_its_class(tmp_path, health_car, monkeypatch,
                                                       failed, word):
    real = health.lib

    class Fails:
        def __getattr__(self, name):
            return getattr(real, name)

        def ecuio_health_export_with(self, options, callback, user, report):
            report._obj.failed_class = failed
            return havne.c.ECUIO_ERR_LOAD_FAILED

    monkeypatch.setattr(health, "lib", Fails())
    with pytest.raises(havne.CheckFailed) as e:
        havne.health_report(health_car, tmp_path / "f.json", "json")
    assert e.value.failed_class == word and isinstance(e.value, havne.Error)
    assert e.value.call == "ecuio_health_export_with"
    Fails.ecuio_health_export_with = lambda self, o, c, u, r: havne.c.ECUIO_ERR_LOAD_FAILED
    with pytest.raises(havne.Error) as e:
        havne.health_report(health_car, tmp_path / "f.json", "json")
    assert not isinstance(e.value, havne.CheckFailed)

def run_report(tmp_path, name, cancel, folder):
    return havne.health_report(folder, tmp_path / name, "json", utc_us=1, cancel=cancel)

@pytest.fixture
def run(health_car):
    return lambda tmp_path, name, cancel: run_report(tmp_path, name, cancel, health_car)

def test_a_cancel_that_never_stops_gives_the_same_report_and_a_stop_at_each_ask_leaves_nothing(tmp_path, run):
    whole = Asks()
    with_cancel = run(tmp_path, "whole.json", whole)
    without = run(tmp_path, "without.json", None)
    assert whole.asked >= 2
    assert with_cancel._replace(path="") == without._replace(path="")
    assert (tmp_path / "whole.json").read_bytes() == (tmp_path / "without.json").read_bytes()
    for at in range(1, whole.asked + 1):
        asks = Asks(at)
        with pytest.raises(havne.Error) as e:
            run(tmp_path, f"stop-{at}.json", asks)
        assert e.value.status == havne.c.ECUIO_ERR_CANCELED
        assert e.value.detail == "the report was canceled" or "canceled" in e.value.words
        assert asks.asked == at and nothing_made(tmp_path, f"stop-{at}.json")

def test_an_exception_a_ctrl_c_and_another_thread_meet_the_cancel_as_they_should(tmp_path, run):
    meets_the_cancel(lambda cancel, name: run(tmp_path, name + ".json", cancel), interrupt_at=2,
                     thread_asks=2, left=lambda name: nothing_made(tmp_path, name + ".json"))

def replayed(**kw):
    return havne.Session(replay_uri("?profile=obd2&speed=max"), **kw)

def drained(stream):
    for _ in stream:
        pass

def test_a_mock_sessions_report_names_neither_its_label_nor_a_path(tmp_path):
    with havne.Session("mock://Weekend car?profile=obd2") as s:
        got = s.health_report(tmp_path / "m.json", "json")
        body = (tmp_path / "m.json").read_text(encoding="utf-8")
        assert "Weekend car" not in body and "Weekend car" not in repr(got)
        assert "mock://<label>?profile=obd2" in body

def test_a_sessions_report_has_no_key_values_until_a_stream_has_read_some(tmp_path):
    with replayed() as s:
        values = s.values(capacity=65536)
        s.start()
        none = s.health_report(tmp_path / "none.json", "json", utc_us=1)
        assert none.values == 0 and none.source == "session" and none.settled is True
        assert none.baseline_read is None
        seen = {}
        for v in values:
            if v.kind not in (havne.c.ECUIO_VALUE_TEXT, havne.c.ECUIO_VALUE_HEX):
                seen[v.name] = v.value
        some = s.health_report(tmp_path / "some.json", "json", utc_us=1)
        assert some.values > 0
        body = json.loads((tmp_path / "some.json").read_text(encoding="utf-8"))
        assert len(body["key_values"]) == some.values
        shown = {k["name"]: k["value"] for k in body["key_values"]}
        assert all(abs(shown[n] - seen[n]) <= 0.5 for n in shown), "the newest of each, to half a unit"
        assert {k["name"] for k in body["key_values"]} <= {n for n, _ in s.signals.values()}
        text = s.health_report(tmp_path / "some.txt", "text", utc_us=1)
        assert text.values == some.values
    with replayed() as s:
        s.start()   # no values stream at all
        assert s.health_report(tmp_path / "nostream.json", "json", utc_us=1).values == 0

def test_values_replace_the_held_ones(tmp_path):
    with replayed() as s:
        values = s.values(capacity=65536)
        s.start()
        drained(values)
        names = [n for n, _ in s.signals.values()]
        held = s.health_report(tmp_path / "held.json", "json", utc_us=1)
        mine = s.health_report(tmp_path / "mine.json", "json", utc_us=1,
                               values=[("RPM", 3000.0, 0)])
        assert mine.values == 1 and held.values > 1 and "RPM" in names
        body = json.loads((tmp_path / "mine.json").read_text(encoding="utf-8"))
        assert [(k["name"], k["value"], k["age_ms"]) for k in body["key_values"]] == \
            [("RPM", 3000, 0)]
        by_id = s.health_report(tmp_path / "id.json", "json", utc_us=1,
                                values=[(next(i for i, (n, _) in s.signals.items()
                                              if n == "RPM"), 3000, 0)])
        assert by_id.values == 1
        assert (tmp_path / "id.json").read_bytes() == (tmp_path / "mine.json").read_bytes()
        empty = s.health_report(tmp_path / "empty.json", "json", utc_us=1, values=[])
        assert empty.values == 0, "an empty values is none, not the held ones"
        for bad, kind in [([("RPM", 1.0)], TypeError), ([("RPM", "1", 0)], TypeError),
                          ([("RPM", True, 0)], TypeError), ([("RPM", 1.0, -1)], ValueError),
                          ([("RPM", 1.0, 1.5)], TypeError), ([(True, 1.0, 0)], ValueError),
                          ([(70000, 1.0, 0)], ValueError), ([("RPM", 1, 0), ("RPM", 2, 0)],
                                                          ValueError),
                          ([("No Such", 1.0, 0)], KeyError), (["RPM"], TypeError)]:
            with pytest.raises(kind):
                s.health_report(tmp_path / "bad.json", "json", values=bad)
        assert nothing_made(tmp_path, "bad.json")

def test_the_report_settles_when_its_diagnostics_are_in(monkeypatch):
    with havne.Session("mock://py?profile=obd2") as s:
        assert s.reports_settled() is True
        real = s.diagnostics

        def asking(channel=0):
            d = real(channel)
            d.flags = (d.flags | havne.c.ECUIO_DIAG_ASKED) & ~havne.c.ECUIO_DIAG_COMPLETE
            return d

        monkeypatch.setattr(s, "diagnostics", asking)
        assert s.reports_settled() is False
        monkeypatch.setattr(s, "diagnostics", real)
        ident = s.identity

        def unfinished(channel=0):
            i = ident(channel)
            i.flags &= ~havne.c.ECUIO_IDENTITY_COMPLETE
            i.items = 3
            return i

        monkeypatch.setattr(s, "identity", unfinished)
        assert s.reports_settled() is False
    with replayed() as s:
        assert s.info.channel_count == 0 and s.reports_settled() is True
