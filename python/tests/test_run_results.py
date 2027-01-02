import contextlib
import importlib.util
import os
import re
import warnings
from pathlib import Path

import pytest

import havne
from havne import _ecuio as e, _operation

from conftest import EXAMPLES, run_example, until
from test_operation import FAKE, FLASH, WORDS, kit  # noqa: F401

ROOT = Path(__file__).resolve().parents[2]
HEADER = (ROOT / "cli" / "operation" / "operation_words.h").read_text("utf-8")
PHASE_WORDS = {"erased", "wrote", "past_floor"}
GOOD = {"saved", "written", "recovered"}
HOLDING = {"recovery_needed", "check_failed"}


def cli_warnings():
    block = re.search(r"kDumpWarnings\[\] = \{(.*?)\};", HEADER, re.S).group(1)
    return [(getattr(e, "ECUIO_OPERATION_CHECK_" + name), word)
            for name, word in re.findall(r"ECUIO_OPERATION_CHECK_(\w+), \"(\w+)\"", block)]


def cli_words():
    plain = re.findall(r"case ECUIO_OPERATION_CHECK_(\w+):\s*return\s*((?:\"[^\"]*\"\s*)+);",
                       HEADER)
    return {name.lower(): "".join(re.findall(r"\"([^\"]*)\"", words)) for name, words in plain}


def cli_dfi_words(dfi):
    case = re.search(r"case ECUIO_OPERATION_CHECK_DFI_CLAIMED: \{.*?write \? ((?:\"[^\"]*\"\s*)+)"
                     r": ((?:\"[^\"]*\"\s*)+),", HEADER, re.S)
    return ["".join(re.findall(r"\"([^\"]*)\"", words)).replace("%02X", f"{dfi:02X}")
            for words in case.groups()]


def ended(monkeypatch, end, checks=0, words=b"core's words", dfi=None, write=False,
          held=None):
    class Core:
        def ecuio_session_get_operation(self, handle, state):
            s = state._obj
            s.generation, s.end, s.checks, s.words = 1, end, checks, words
            return e.ECUIO_OK

        def ecuio_plugin_operation_step(self, plugin, index, step, out):
            out._obj.kind, out._obj.dfi = e.ECUIO_STEP_DOWNLOAD, dfi
            return e.ECUIO_OK

        def ecuio_plugin_operation(self, plugin, index, out):
            out._obj.rx_id = 0x7E8
            return e.ECUIO_OK

        def ecuio_session_get_module_recovery(self, handle, channel, out):
            state = (held or {}).get(channel, e.ECUIO_RECOVERY_NONE)
            if state is None:
                return e.ECUIO_ERR_IN_USE
            out._obj.state = state
            return e.ECUIO_OK

    class Owner:
        _plugin = (None if dfi is None and held is None
                   else type("Plugin", (), {"_handle": None}))
        modules = [(0x7E9, 0x7E1), (0x7E8, 0x7E0)]

        def _handle(self):
            return None

    monkeypatch.setattr(_operation, "lib", Core())
    return _operation.Operation(Owner(), write)


ENDS = sorted(_operation._ENDS.items())


@pytest.mark.parametrize("end, word", [x for x in ENDS if x[1] != "none"],
                         ids=[w for _, w in ENDS if w != "none"])
def test_a_result_is_the_state_for_a_good_end_and_else_run_ended(monkeypatch, end, word):
    op = ended(monkeypatch, end)
    if word in GOOD:
        s = op.result(5)
        assert (s.end, s.words) == (word, "core's words") and s == op.wait(5)
        return
    with pytest.raises(havne.RunEnded) as why:
        op.result(5)
    assert (why.value.end, why.value.words) == (word, "core's words")
    assert why.value.state == op.wait(5)
    assert why.value.recover_next is (word in HOLDING)
    assert ("recover() is next" in str(why.value)) is (word in HOLDING)
    assert not isinstance(why.value, havne.Error)
    for held, recovery, holds in [
            ({1: e.ECUIO_RECOVERY_NEEDED}, "needed", True),
            ({1: e.ECUIO_RECOVERY_UNREADABLE}, "unreadable", True),
            ({0: e.ECUIO_RECOVERY_NEEDED}, "none", word in HOLDING),
            ({1: None}, None, word in HOLDING)]:
        op = ended(monkeypatch, end, held=held)
        with pytest.raises(havne.RunEnded) as why:
            op.result(5)
        assert (why.value.recovery, why.value.recover_next) == (recovery, holds), held
        assert op.recover_next() is holds
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            with pytest.raises(havne.RunEnded) as why:
                ended(monkeypatch, end, e.ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT,
                      held=held).result(5)
        assert why.value.recover_next is holds, held


@pytest.mark.parametrize("raised", [KeyboardInterrupt, TimeoutError, SystemExit])
def test_a_result_takes_waits_stops_and_holds_as_they_are(monkeypatch, raised):
    op = ended(monkeypatch, e.ECUIO_OPERATION_END_WRITTEN)
    asked = []

    def wait(timeout_s=None, poll_s=0.05):
        asked.append((timeout_s, poll_s))
        raise raised()

    monkeypatch.setattr(op, "wait", wait)
    with warnings.catch_warnings(record=True) as seen:
        warnings.simplefilter("always")
        with pytest.raises(raised):
            op.result(7, 0.2)
    assert asked == [(7, 0.2)] and seen == []
    battery = e.ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT
    for end, checks, told in [
            (e.ECUIO_OPERATION_END_WRITTEN, e.ECUIO_OPERATION_CHECK_PAST_FLOOR | battery,
             ["no_battery_support"]),
            (e.ECUIO_OPERATION_END_NONE, battery, [])]:
        run = ended(monkeypatch, end, checks)
        monkeypatch.setattr(run, "wait", wait)
        with warnings.catch_warnings(record=True) as seen:
            warnings.simplefilter("always")
            with pytest.raises(raised):
                run.result(7, 0.2)
        assert [w.message.check for w in seen] == told
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            with pytest.raises(raised) as why:
                run.result(7, 0.2)
        assert isinstance(why.value.__context__, havne.OperationWarning) is bool(told)


def test_a_result_warns_each_check_havne_cli_warns_on_in_its_words(monkeypatch):
    table = cli_warnings()
    assert table and {w for _, w in table} >= PHASE_WORDS | {"no_battery_support"}
    every = 0
    for bit, _ in table:
        every |= bit
    words = cli_words()
    for end, write in ((e.ECUIO_OPERATION_END_WRITTEN, True),
                       (e.ECUIO_OPERATION_END_RECOVERY_NEEDED, False)):
        op = ended(monkeypatch, end, every, dfi=0x1A, write=write)
        with warnings.catch_warnings(record=True) as seen:
            warnings.simplefilter("always")
            with contextlib.suppress(havne.RunEnded):
                op.result(5)
        assert all(w.category is havne.OperationWarning for w in seen)
        assert [w.message.check for w in seen] == [w for _, w in table if w not in PHASE_WORDS]
        for w in seen:
            assert w.filename == __file__, w.filename
            if w.message.check in words:
                assert str(w.message) == words[w.message.check], w.message.check
        dfi = [str(w.message) for w in seen if w.message.check == "dfi_claimed"]
        assert dfi == [cli_dfi_words(0x1A)[0 if write else 1]]
    assert "no_battery_support" in words and "volts_low" not in words
    with warnings.catch_warnings(record=True) as seen:
        warnings.simplefilter("always")
        ended(monkeypatch, e.ECUIO_OPERATION_END_WRITTEN,
              e.ECUIO_OPERATION_CHECK_DFI_CLAIMED).result(5)
    assert "(dfi" not in str(seen[0].message) and "plugin states; Havne" in str(seen[0].message)
    op = ended(monkeypatch, e.ECUIO_OPERATION_END_WRITTEN,
               e.ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT)
    with warnings.catch_warnings(record=True) as seen:
        warnings.simplefilter("default")
        for _ in range(2):
            op.result(5)
    assert [w.message.check for w in seen] == ["no_battery_support"] * 2


def test_a_result_with_only_phase_checks_warns_nothing(monkeypatch):
    phases = sum(bit for bit, w in cli_warnings() if w in PHASE_WORDS)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        assert ended(monkeypatch, e.ECUIO_OPERATION_END_WRITTEN, phases).result(5).end == "written"
        assert ended(monkeypatch, e.ECUIO_OPERATION_END_WRITTEN, 0).result(5).end == "written"


def test_a_warning_raised_as_an_error_comes_after_the_end_and_stops_nothing(monkeypatch):
    op = ended(monkeypatch, e.ECUIO_OPERATION_END_WRITTEN,
               e.ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        with pytest.raises(havne.OperationWarning) as raised:
            op.result(5)
        assert raised.value.check == "no_battery_support"
        assert op.state().end == "written"
        op = ended(monkeypatch, e.ECUIO_OPERATION_END_RECOVERY_NEEDED,
                   e.ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT)
        with pytest.raises(havne.RunEnded) as short:
            op.result(5)
        assert (short.value.end, short.value.recover_next) == ("recovery_needed", True)
        assert short.value.__cause__.check == "no_battery_support"


def test_wait_warns_nothing(monkeypatch):
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        op = ended(monkeypatch, e.ECUIO_OPERATION_END_RECOVERY_NEEDED, 0xFFFFFFFF)
        assert op.wait(5).end == "recovery_needed"


def test_check_names_are_havne_clis_words(monkeypatch):
    for bit, word in cli_warnings():
        assert ended(monkeypatch, 0, bit).state().check_names() == [word]
    assert ended(monkeypatch, 0, 0).state().check_names() == []
    both = e.ECUIO_OPERATION_CHECK_READ_BACK | e.ECUIO_OPERATION_CHECK_VOLTS_LOW
    assert ended(monkeypatch, 0, both).state().check_names() == ["volts_low", "read_back"]
    assert ended(monkeypatch, 0, 0x80000000).state().check_names() == ["0x80000000"]
    readings = (e.ECUIO_OPERATION_CHECK_VOLTS | e.ECUIO_OPERATION_CHECK_VOLTS_FROM_ECU |
                e.ECUIO_OPERATION_CHECK_RPM | e.ECUIO_OPERATION_CHECK_KMH)
    assert ended(monkeypatch, 0, readings).state().check_names() == []
    assert ended(monkeypatch, 0, readings | e.ECUIO_OPERATION_CHECK_VOLTS_LOW).state(
        ).check_names() == ["volts_low"]


REASONS = [
    (e.ECUIO_ERR_CONSENT_REQUIRED, "no consent was given to the plugin whose plan this is",
     "no_consent"),
    (e.ECUIO_ERR_INVALID_ARGUMENT, "confirm the vehicle is parked first: ignition on", None),
    (e.ECUIO_ERR_INVALID_ARGUMENT, "start it with the unlock allowed", None),
    (e.ECUIO_ERR_INVALID_ARGUMENT, "the plan ends by clearing the module's trouble codes: "
     "confirm the clear first", None),
    (e.ECUIO_ERR_IN_USE, "a run is under way in this session", None),
    (e.ECUIO_ERR_IN_USE, "the module's software was left part-written: recover it first",
     None),
    (e.ECUIO_ERR_TOO_SOON, "no consent parked part-written", None),
]


@pytest.mark.parametrize("status, detail, reason", REASONS)
def test_a_refusals_reason_is_cores_status_never_its_words(status, detail, reason):
    assert havne.Error(status, "words", detail, "call").reason == reason
    assert havne.Error(status, "words", "", "call").reason == reason
    assert havne.TooSoon(status, "words", detail).reason == reason
    assert set(havne.Error.REASONS) == {"parked", "unlock", "clear", "run_under_way",
                                        "part_written", "no_consent"}


class Bare(_operation._Run):
    modules = [(0x7E8, 0x7E0)]
    _plugin = None

    def _handle(self):
        return None


def refusing_core(monkeypatch, refuses=()):
    calls = []

    class Core:
        def __getattr__(self, name):
            def call(*args):
                calls.append(name)
                if name in refuses:
                    return e.ECUIO_ERR_IN_USE
                return e.ECUIO_OK
            return call

    monkeypatch.setattr(_operation, "lib", Core())
    return calls


STARTS = [("dump", lambda s: s.dump(0)), ("flash", lambda s: s.flash(0)),
          ("restore", lambda s: s.restore(0, image="copy.havnedump")),
          ("recover", lambda s: s.recover(0))]


@pytest.mark.parametrize("what, start", STARTS, ids=[s[0] for s in STARTS])
def test_with_no_folder_anywhere_nothing_is_asked_of_core(monkeypatch, what, start):
    calls = refusing_core(monkeypatch)
    with pytest.raises(ValueError, match="journal_folder="):
        start(Bare())
    with pytest.raises(ValueError, match="journal_folder="):
        Bare().recoveries()
    assert calls == []


def test_recoveries_wait_for_a_folder_core_took(monkeypatch):
    calls = refusing_core(monkeypatch, ("ecuio_session_journal_folder",
                                        "ecuio_session_operation_start_from"))
    s = Bare()
    with pytest.raises(havne.Error):
        s.journal_folder("x")
    with pytest.raises(havne.Error):
        s.flash(0, "run")
    monkeypatch.setattr(s, "_dump_plan", lambda plan: plan)
    s.dump(0, "run")
    with pytest.raises(ValueError, match="journal_folder="):
        s.recoveries()
    calls = refusing_core(monkeypatch)
    s.flash(0, "run")
    with pytest.raises(ValueError, match="journal_folder="):
        s.recoveries()
    two = [(0x7E8, 0x7E0), (0x7E9, 0x7E1)]

    def plan(plugin, index, out):
        out._obj.rx_id = 0x7E8
        return e.ECUIO_OK

    def needed(handle, channel, out):
        calls.append("ecuio_session_get_module_recovery")
        out._obj.state = e.ECUIO_RECOVERY_NEEDED if channel == 0 else e.ECUIO_RECOVERY_NONE
        return e.ECUIO_OK

    monkeypatch.setattr(_operation.lib, "ecuio_plugin_operation", plan, raising=False)
    monkeypatch.setattr(_operation.lib, "ecuio_session_get_module_recovery", needed,
                        raising=False)
    s.modules, s._plugin = two, type("Plugin", (), {"_handle": None})
    s.flash(0, "run")
    assert [(r.rx_id, r.state) for r in s.recoveries()] == [(0x7E8, "needed"),
                                                           (0x7E9, "unknown")]
    assert calls[-3:] == ["ecuio_session_operation_start_from",
                          "ecuio_session_get_module_recovery",
                          "ecuio_session_get_module_recovery"]
    s = Bare()
    s.modules = two
    s.journal_folder("x")
    assert [(r.rx_id, r.state) for r in s.recoveries()] == [(0x7E8, "needed"),
                                                           (0x7E9, "none")]
    assert calls[-3:] == ["ecuio_session_journal_folder", "ecuio_session_get_module_recovery",
                          "ecuio_session_get_module_recovery"]


@contextlib.contextmanager
def foldered(kit, flash="1", plugin=None):
    kit["env"].setenv("ECUIO_FAKE_FLASH", flash)
    uri = f"j2534://{FAKE.replace(os.sep, '/')}?identify=0&diagnose=0"
    with havne.Session(uri, plugin=plugin or kit["plugin"], journal_folder=kit["folder"]) as s:
        with havne.ConsentStore(kit["store"]) as store:
            s.apply_consent(store)
        s.start()
        until("the module's conversation talks",
              lambda: s.conversation("pcm").state == "talking")
        yield s


def test_the_sessions_folder_is_each_runs_own_and_its_results_read(kit):
    seen = []
    starts = ("ecuio_session_operation_start", "ecuio_session_operation_start_from",
              "ecuio_session_operation_restore")
    for name in starts:
        def spy(handle, q, folder, *rest, real=getattr(_operation.lib, name), name=name):
            seen.append((name, folder))
            return real(handle, q, folder, *rest)

        kit["env"].setattr(_operation.lib, name, spy)
    chain = havne.Plugin(str(kit["file"].parent / "chain.json"))
    with havne.ConsentStore(kit["store"]) as store:
        store.give(chain, chain.terms)
    with foldered(kit, plugin=chain) as s:
        assert s.dump("dump-code", parked=True, may_unlock=True,
                      may_clear=True).result(60).end == "saved"
    with foldered(kit) as s:
        assert [r.state for r in s.recoveries()] == ["none"]
        assert s.flash(FLASH, own_restore=True, **WORDS).result(60).end == "written"
        assert s.restore(FLASH, image=kit["copy"], **WORDS).result(60).end == "written"
        with pytest.raises(havne.Error) as refused:
            s.flash(FLASH, own_restore=True, **dict(WORDS, parked=False))
        assert (refused.value.name, refused.value.reason) == ("INVALID_ARGUMENT", None)
        with warnings.catch_warnings(record=True) as told:
            warnings.simplefilter("always")
            s.flash(FLASH, own_restore=True, **dict(WORDS, battery_support=False)).result(60)
        assert "no_battery_support" in [w.message.check for w in told
                                        if w.category is havne.OperationWarning]
    with foldered(kit, "silent") as s:
        with pytest.raises(havne.RunEnded) as stopped:
            s.flash(FLASH, own_restore=True, **WORDS).result(60)
        assert (stopped.value.end, stopped.value.recover_next) == ("recovery_needed", True)
    with foldered(kit) as s:
        until("the car's journal is read", lambda: s.recoveries()[0].state == "needed")
        assert s.recover(FLASH, **WORDS).result(60).end == "recovered"
    assert {n for n, _ in seen} == set(starts)
    assert {f for _, f in seen} == {os.fspath(kit["folder"]).encode()}


def flash_example():
    spec = importlib.util.spec_from_file_location("flash_example",
                                                  os.path.join(EXAMPLES, "flash.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


ARGV = ["mock://", "plugin.json", "folder", "flash", "--plan", "p", "--consent-store", "c"]


def test_the_example_says_a_held_write_at_once(monkeypatch, capsys):
    flash = flash_example()

    class Held:
        def __init__(self, *args, **kw):
            pass

        def __enter__(self):
            return self

        def __exit__(self, *exc):
            return False

        apply_consent = start = __init__

        def conversation_ecus(self):
            return ["pcm"]

        def conversation(self, ecu):
            return type("Conversation", (), {"state": "talking"})

    for name in ("Plugin", "Session", "ConsentStore"):
        monkeypatch.setattr(havne, name, Held)
    before = []

    def run(s, args):
        _operation._say_held("the stop", 1)
        before.append(capsys.readouterr().err)
        return 0

    monkeypatch.setattr(flash, "run", run)
    assert flash.main(ARGV) == 0
    assert "flash: warning WriteHeldWarning: the stop waits for the run's end" in before[0]
    assert flash.parse(ARGV).seconds is None


def test_the_examples_exits(monkeypatch, capsys):
    flash = flash_example()
    with pytest.raises(SystemExit) as usage:
        flash.parse(ARGV[:3] + ["restore"] + ARGV[4:])
    assert usage.value.code == 2 and "--image" in capsys.readouterr().err
    refused = havne.Error(e.ECUIO_ERR_CONSENT_REQUIRED, "words", "no consent")
    ends = {}

    def op(raised=None, end="none", held=False):
        class Op:
            def result(self, seconds):
                raise raised

            def state(self):
                return type("State", (), {"end": end})

            def recover_next(self):
                if isinstance(held, Exception):
                    raise held
                return held

        return Op()

    short = havne.RunEnded(ended(monkeypatch, e.ECUIO_OPERATION_END_RECOVERY_NEEDED).state())
    for name, start, rc, said in [
            ("refused", refused, 2, "refused (no_consent): no consent"),
            ("wrong", ValueError("no plan"), 2, "flash: no plan"),
            ("short", op(short), 1, "run it again as recover"),
            ("lost", op(refused), 3, "check the module with recover"),
            ("early", op(TimeoutError("late")), 4, "the session's close stops it"),
            ("held", op(TimeoutError("late"), "canceled", True), 4,
             "the run ended canceled\nflash: run it again as recover"),
            ("whole", op(TimeoutError("late"), "recovery_needed"), 4,
             "the run ended recovery_needed\n"),
            ("unread", op(TimeoutError("late"), "canceled", refused), 3,
             "check the module with recover")]:
        class S:
            def flash(self, plan, **kw):
                if isinstance(start, Exception):
                    raise start
                return start

        ends[name] = flash.run(S(), flash.parse(ARGV + ["--seconds", "1"]))
        err = capsys.readouterr().err
        assert ends[name] == rc and said in err, (name, err)
        assert ("refused" in err) is (name == "refused"), err


def example(kit, command, *extra):
    return run_example("flash.py", f"j2534://{FAKE.replace(os.sep, '/')}?identify=0&diagnose=0",
                       str(kit["file"]), str(kit["folder"]), command,
                       "--consent-store", str(kit["store"]), *extra, timeout=180)


def test_the_example_runs_each_plan_on_the_simulated_ecu(kit):
    kit["env"].setenv("ECUIO_FAKE_FLASH", "1")
    chain = havne.Plugin(str(kit["file"].parent / "chain.json"))
    with havne.ConsentStore(kit["store"]) as store:
        store.give(chain, chain.terms)
    rc, out, err = run_example(
        "flash.py", f"j2534://{FAKE.replace(os.sep, '/')}?identify=0&diagnose=0",
        str(kit["file"].parent / "chain.json"), str(kit["folder"]), "dump", "--plan",
        "dump-code", "--consent-store", str(kit["store"]), "--parked", "--may-unlock",
        "--may-clear", timeout=180)
    assert rc == 0 and "saved" in out and ".havnedump" in out, (out, err)
    words = ["--parked", "--battery-support", "--may-unlock"]
    rc, out, err = example(kit, "flash", "--plan", FLASH, "--own-restore", "--parked",
                           "--may-unlock")
    assert rc == 0 and "written" in out, (out, err)
    assert "no_battery_support" in err, err
    rc, out, err = example(kit, "restore", "--plan", FLASH, "--image", kit["copy"], *words)
    assert rc == 0 and "written" in out, (out, err)
    rc, out, err = example(kit, "flash", "--plan", FLASH, "--own-restore", "--may-unlock")
    assert rc == 2 and "parked" in err and "written" not in out, (out, err)
    kit["env"].setenv("ECUIO_FAKE_FLASH", "silent")
    rc, out, err = example(kit, "flash", "--plan", FLASH, "--own-restore", *words)
    assert rc == 1 and "recovery_needed" in err and "recover" in err, (out, err)
    kit["env"].setenv("ECUIO_FAKE_FLASH", "1")
    rc, out, err = example(kit, "recover", "--plan", FLASH, *words)
    assert rc == 0 and "recovered" in out, (out, err)
