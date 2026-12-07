import ctypes
import json
import os

import pytest

import havne
from havne._core import lib
from conftest import ROOT, Asks, meets_the_cancel, nothing_made, partials

CSV = os.path.join(ROOT, "tests", "fixtures", "import", "csv")
LOG = (
    "(1700000000.250000) can0 7DF#0201000000000000\n"
    "(1700000000.254000) can0 7E8#04410C1AF8\n"
    "(1700000000.350000) can1 7E8#04410C0FA0\n"
)

def test_an_obdb_import_through_the_declarations_is_freed_by_core():
    with open(os.path.join(ROOT, "tests", "fixtures", "obdb", "example-car.json"), "rb") as f:
        data = f.read()
    out, length = ctypes.POINTER(ctypes.c_char)(), ctypes.c_size_t()
    rc = lib.ecuio_obdb_import(data, len(data), None, havne.c.ecuio_obdb_note_fn(), None,
                               ctypes.byref(out), ctypes.byref(length))
    assert rc == havne.c.ECUIO_OK
    try:
        converted = ctypes.string_at(out, length.value)
    finally:
        lib.ecuio_obdb_free(out)
    assert json.loads(converted)["havne_signals"] == 1
    havne.SignalFile(converted)

def column_map(name):
    with open(os.path.join(CSV, name, "map.json"), encoding="utf-8") as f:
        return json.load(f)

def test_a_loggers_csv_imports_by_its_map_and_reads_back(tmp_path):
    folder = tmp_path / "logger-a"
    got = havne.import_csv(os.path.join(CSV, "logger-a", "log.csv"), folder,
                           column_map("logger-a"))
    assert got == havne.Imported(str(folder), 11, 0, 0, 0, 22, 1, None, 1_750_000, 0)
    assert sorted(os.listdir(folder)) == ["events.log", "signals.csv"]
    with havne.Recording(folder) as r:
        assert r.info.utc_start_us == 0
        assert [s.name for s in r.signals] == ["RPM", "Engine Load", "Lambda"]
        rpm = r.signal("RPM")
        assert (rpm.samples, rpm.lowest, rpm.highest, rpm.unit) == (8, 780.5, 3420.25, "rpm")
        assert r.text_at("Lambda", 1_000_000) == ("0.86", 1_000_000)

def test_a_refused_map_raises_cores_words_and_makes_nothing(tmp_path):
    folder = tmp_path / "refused"
    bad = {**column_map("logger-a"), "shade": "red"}
    with pytest.raises(havne.Error) as e:
        havne.import_csv(os.path.join(CSV, "logger-a", "log.csv"), folder, bad)
    assert e.value.status == havne.c.ECUIO_ERR_LOAD_FAILED
    assert "'shade'" in e.value.detail
    assert not os.path.exists(folder)
    assert not partials(tmp_path, "refused")
    with pytest.raises(TypeError):
        havne.import_csv(os.path.join(CSV, "logger-a", "log.csv"), folder, 3)

def test_a_candump_log_imports_and_decodes_through_obd2(tmp_path):
    log = tmp_path / "bus.log"
    log.write_text(LOG, encoding="utf-8", newline="\n")
    with pytest.raises(havne.Error) as e:
        havne.import_candump(log, tmp_path / "both")
    assert "can0 and can1" in e.value.detail
    assert not os.path.exists(tmp_path / "both")
    folder = tmp_path / "rec"
    got = havne.import_candump(log, folder, interface="can0")
    assert (got.frames, got.interfaces, got.values, got.utc_start_us,
            got.duration_us) == (2, 2, 0, 1700000000250000, 4000)
    with havne.Recording(folder, profile="obd2") as r:
        rpm = r.signal("RPM")
        assert (rpm.samples, rpm.lowest) == (1, 1726.0)

def candump_import(tmp_path, name, cancel):
    log = tmp_path / "bus.log"
    log.write_text(LOG, encoding="utf-8", newline="\n")
    return havne.import_candump(log, tmp_path / name, interface="can0", cancel=cancel)

def csv_import(tmp_path, name, cancel):
    return havne.import_csv(os.path.join(CSV, "logger-a", "log.csv"), tmp_path / name,
                            column_map("logger-a"), cancel=cancel)

IMPORTS = [candump_import, csv_import]

@pytest.mark.parametrize("run", IMPORTS)
def test_a_cancel_that_never_stops_imports_the_same_and_a_stop_at_each_ask_leaves_nothing(
        tmp_path, run):
    whole = Asks()
    with_cancel = run(tmp_path, "whole", whole)
    without = run(tmp_path, "without", None)
    assert whole.asked >= 2
    assert with_cancel._replace(folder="") == without._replace(folder="")
    for f in os.listdir(tmp_path / "whole"):
        assert (tmp_path / "whole" / f).read_bytes() == (tmp_path / "without" / f).read_bytes()
    for at in range(1, whole.asked + 1):
        asks = Asks(at)
        with pytest.raises(havne.Error) as e:
            run(tmp_path, f"stop-{at}", asks)
        assert e.value.status == havne.c.ECUIO_ERR_CANCELED
        assert e.value.detail == "the import was canceled"
        assert asks.asked == at
        assert nothing_made(tmp_path, f"stop-{at}")

@pytest.mark.parametrize("run", IMPORTS)
def test_an_exception_a_ctrl_c_and_another_thread_meet_the_cancel_as_they_should(tmp_path, run):
    meets_the_cancel(lambda cancel, name: run(tmp_path, name, cancel), interrupt_at=2, thread_asks=2,
                     left=lambda name: nothing_made(tmp_path, name))
    assert os.path.isdir(tmp_path / "thread")

def test_a_refused_guess_or_import_is_cores_error(tmp_path):
    numbers = tmp_path / "numbers.csv"
    numbers.write_text("1,2\n3,4\n", encoding="utf-8", newline="\n")
    for call in (lambda: havne.guess_csv_map(numbers),
                 lambda: havne.import_csv(numbers, tmp_path / "rec")):
        with pytest.raises(havne.Error) as e:
            call()
        assert e.value.status == havne.c.ECUIO_ERR_LOAD_FAILED
    assert not os.path.exists(tmp_path / "rec")
