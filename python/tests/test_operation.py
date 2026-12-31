import contextlib
import ctypes
import gc
import hashlib
import json
import os
import signal
import subprocess
import sys
import threading
import warnings

import pytest

import havne

from conftest import Emulator, havne_cli, skip_or_fail, until

FLASH = "flash-code"
WORDS = {"parked": True, "battery_support": True, "may_unlock": True}
FAKE = os.environ.get("HAVNE_FAKE_J2534_DLL", "")
WRITER = os.environ.get("HAVNE_WRITE_FIXTURE", "")


@pytest.fixture
def kit(tmp_path, monkeypatch):
    if not FAKE:
        pytest.skip("no fake J2534 DLL: Windows' alone")
    if not WRITER:
        skip_or_fail("no cli_write_fixture (HAVNE_WRITE_FIXTURE)")
    folder = tmp_path / "backups"
    folder.mkdir()
    plugin, raw = tmp_path / "flash.json", tmp_path / "image.bin"
    close = tmp_path / "close.json"
    done = subprocess.run([WRITER, str(plugin), str(folder), str(raw),
                           str(tmp_path / "plans.json"), str(tmp_path / "chain.json"),
                           str(tmp_path / "kernel.json"), str(close)],
                          capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    names = json.loads(done.stdout)
    p, closing = havne.Plugin(str(plugin)), havne.Plugin(str(close))
    with havne.ConsentStore(tmp_path / "consent.json") as store:
        store.give(p, p.terms)
        store.give(closing, closing.terms)
    monkeypatch.setenv("ECUIO_FAKE_ENGINE_OFF", "1")
    return {"plugin": p, "closing": closing, "folder": folder, "raw": raw, "file": plugin,
            "copy": names["copy"],
            "current": names["current"], "store": tmp_path / "consent.json",
            "env": monkeypatch}


def started(kit, flash="1", plugin="plugin", identify="0", **knobs):
    kit["env"].setenv("ECUIO_FAKE_FLASH", flash)
    for knob, value in knobs.items():
        kit["env"].setenv(knob, value)
    uri = f"j2534://{FAKE.replace(os.sep, '/')}?identify={identify}&diagnose=0"
    s = havne.Session(uri, plugin=kit[plugin])
    with havne.ConsentStore(kit["store"]) as store:
        s.apply_consent(store)
    s.journal_folder(kit["folder"])
    s.start()
    until("the module's conversation talks",
          lambda: s.conversation("pcm").state == "talking")
    return s


@contextlib.contextmanager
def fake(kit, flash="1", plugin="plugin", identify="0", **knobs):
    with started(kit, flash, plugin, identify, **knobs) as s:
        yield s


RUNS = [
    ("flash", lambda s, k: s.flash(FLASH, k["folder"], own_restore=True, **WORDS), 0, True,
     False),
    ("restore", lambda s, k: s.restore(FLASH, k["folder"], k["copy"], **WORDS),
     havne.c.ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION, True, False),
    ("codes kept", lambda s, k: s.flash(FLASH, k["folder"], own_restore=True,
                                        clear_caused=False, **WORDS), 0, False, False),
]


@pytest.mark.parametrize("what, start, checks, cleared, verified", RUNS,
                         ids=[r[0] for r in RUNS])
def test_a_run_writes_every_sector(kit, what, start, checks, cleared, verified):
    with fake(kit, ECUIO_FAKE_MODULE_CODES="caused") as s:
        op = start(s, kit)
        run = op.wait(60)
        assert (run.end, run.sectors, run.sectors_done) == ("written", 2, 2), run.words
        assert run.checks & havne.c.ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION == checks
        assert run.verified is verified, run.words
        assert [r.state for r in s.recoveries()] == ["none"]
        held = s.wait_module_codes(s.read_module_codes(0)).held
        assert (held == 0) == cleared, (held, op.codes())


CONFIRMATIONS = [
    ("parked", dict(WORDS, parked=False, own_restore=True), "parked"),
    ("the unlock", dict(WORDS, may_unlock=False, own_restore=True), "start it with the unlock allowed"),
]


def test_each_confirmation_is_a_keyword_and_its_absence_is_cores_refusal(kit):
    with fake(kit) as s:
        for what, words, refusal in CONFIRMATIONS:
            with pytest.raises(havne.Error) as refused:
                s.flash(FLASH, kit["folder"], **words)
            assert refused.value.name == "INVALID_ARGUMENT", (what, refused.value.detail)
            assert refusal in refused.value.detail, (what, refused.value.detail)
        with pytest.raises(havne.Error) as changed:
            s.flash(FLASH, kit["folder"], file=kit["raw"], sha256="0" * 64, **WORDS)
        assert changed.value.name == "INVALID_ARGUMENT", changed.value.detail
        assert "SHA-256 isn't the one named" in changed.value.detail
        with pytest.raises(ValueError, match="go together"):
            s.flash(FLASH, kit["folder"], file=kit["raw"], **WORDS)
        with pytest.raises(ValueError, match="plan 'flash-code' is a flash: use flash"):
            s.dump(FLASH, kit["folder"], **WORDS)
        assert s.recoveries()[0].state == "none"


def test_your_file_is_flashed_on_a_car_link_and_recovered_by_it(kit):
    sha = hashlib.sha256(kit["raw"].read_bytes()).hexdigest()
    with fake(kit) as s:
        written = s.flash(FLASH, kit["folder"], file=kit["raw"], sha256=sha,
                          own_restore=kit["raw"], own_sha256=sha, **WORDS).wait(60)
        assert (written.end, written.sectors) == ("written", 2), written.words
        assert written.checks & havne.c.ECUIO_OPERATION_CHECK_OWN_RESTORE
        assert not written.checks & havne.c.ECUIO_OPERATION_CHECK_IDENT_UNCHECKED
        with pytest.raises(havne.Error) as swapped:
            s.flash(FLASH, kit["folder"], file=kit["raw"], sha256=sha,
                    own_restore=kit["raw"], own_sha256="0" * 64, **WORDS)
        assert swapped.value.name == "INVALID_ARGUMENT", swapped.value.detail
        assert "your restore file's SHA-256 isn't the one named" in swapped.value.detail
        stock = havne._operation._sha256_of
        kit["env"].setattr(havne._operation, "_sha256_of", lambda path: "0" * 64)
        with pytest.raises(havne.Error) as changed:
            s.flash(FLASH, kit["folder"], file=kit["raw"], sha256=sha,
                    own_restore=kit["raw"], **WORDS)
        kit["env"].setattr(havne._operation, "_sha256_of", stock)
        assert changed.value.name == "INVALID_ARGUMENT", changed.value.detail
        assert "your restore file's SHA-256 isn't the one named" in changed.value.detail
        with pytest.raises(ValueError, match="takes that file by its path alone"):
            s.flash(FLASH, kit["folder"], own_restore=kit["raw"], own_sha256=sha, **WORDS)
        assert s.recoveries()[0].state == "none", "nothing was asked of the module"
        with pytest.raises(havne.Error) as unpinned:
            s.restore(FLASH, kit["folder"], kit["raw"], raw=True, **WORDS)
        assert unpinned.value.name == "NOT_IMPLEMENTED", unpinned.value.detail
        pinned = s.restore(FLASH, kit["folder"], kit["raw"], raw=True, sha256=sha, **WORDS)
        assert pinned.wait(60).end == "written"
    with fake(kit, "silent") as s:
        stopped = s.flash(FLASH, kit["folder"], file=kit["raw"], sha256=sha, **WORDS).wait(60)
        assert stopped.end == "recovery_needed", stopped.words
    with fake(kit) as s:
        held = until("the car's journal is read",
                     lambda: s.recoveries()[0].state != "none" and s.recoveries()[0])
        assert (held.state, held.image) == ("needed", sha), held
        assert held.flags & havne.c.ECUIO_RECOVERY_RESTORE_RAW
        run = s.flash(FLASH, kit["folder"], file=kit["raw"], sha256=sha, **WORDS)
        assert run.wait(60).end == "recovered"


@pytest.mark.parametrize("again", ["recover", "flash"])
def test_a_stopped_flash_leaves_a_notice_and_is_recovered(kit, again):
    with fake(kit, "silent") as s:
        stopped = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS).wait(60)
        assert stopped.end == "recovery_needed", stopped.words
        assert stopped.verified is False, stopped.words
    with fake(kit) as s:
        held = until("the car's journal is read",
                     lambda: s.recoveries()[0].state != "none" and s.recoveries()[0])
        assert (held.state, held.image) == ("needed", ""), held
        assert held.flags & havne.c.ECUIO_RECOVERY_OWN_RESTORE
        if again == "flash":
            run = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
        else:
            run = s.recover(FLASH, kit["folder"], **WORDS)
        recovered = run.wait(60)
        assert recovered.end == "recovered", recovered.words
        assert s.recoveries()[0].state == "recovered"


@pytest.mark.parametrize("call", ["flash", "recover"])
@pytest.mark.parametrize("same_car", [False, True])
def test_the_car_is_confirmed_only_by_same_car(kit, monkeypatch, call, same_car):
    from havne import _operation
    flags = []
    real = _operation.lib.ecuio_session_operation_start_from

    def seen(handle, q, folder, own):
        flags.append(q._obj.flags)
        return real(handle, q, folder, own)

    monkeypatch.setattr(_operation.lib, "ecuio_session_operation_start_from", seen)
    with fake(kit) as s:
        with contextlib.suppress(havne.Error):
            getattr(s, call)(FLASH, kit["folder"], same_car=same_car, **WORDS).wait(60)
    assert flags, "the run was asked"
    assert bool(flags[0] & havne.c.ECUIO_OPERATION_SAME_CAR) == same_car


def test_a_candidate_is_picked_and_recovered_on_the_persons_word(kit):
    def begun(s):
        try:
            return s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
        except havne.Error as e:
            assert e.status == havne.c.ECUIO_ERR_TOO_SOON, e
            return None

    with fake(kit, "silent", identify="1") as s:
        stopped = until("the car's VIN is read", lambda: begun(s)).wait(60)
        assert stopped.end == "recovery_needed", stopped.words
    with fake(kit, "1,boot", identify="1", ECUIO_FAKE_NO_VIN="1") as s:
        until("no module answered the VIN",
              lambda: s.recovery_candidates(0) or None)
        def unpicked():
            try:
                return ("started", s.recover(FLASH, kit["folder"], **WORDS))
            except havne.Error as e:
                return None if e.status == havne.c.ECUIO_ERR_TOO_SOON else e

        unplaced = until("the VIN is given up", unpicked)
        assert "pick it among the module's candidates" in str(unplaced), unplaced
        listed = until("the candidate is listed", lambda: s.recovery_candidates(0))
        assert len(listed) == 1, listed
        k = listed[0]
        assert (k.index, k.recovery.state) == (0, "needed"), k
        assert k.journal.endswith(".havnejournal") and k.vin and k.utc > 0, k
        assert (k.part, k.hardware, k.ecu_name) != ("", "", ""), k
        assert (k.pins, k.file) == (0, ""), k
        with pytest.raises(havne.Error) as refused:
            s.recover(FLASH, kit["folder"], candidate=k.index, **WORDS)
        assert refused.value.name == "INVALID_ARGUMENT", refused.value.detail
        assert refused.value.detail == (
            "the journal holds none of the ids the plan says the bootloader answers: "
            "compare its car, part and hardware numbers with the module's label and "
            "confirm this is its car; nothing was sent")
        held = s.recovery_candidates(0)[0].recovery
        assert (held.state, held.sectors_written) == (k.recovery.state,
                                                     k.recovery.sectors_written), held
        sha = hashlib.sha256(kit["raw"].read_bytes()).hexdigest()
        picks = [("no image", {}), ("copy", {"image": kit["copy"]}),
                 ("raw", {"image": kit["raw"], "raw": True, "sha256": sha})]
        asked, lib = [], havne._operation.lib
        reals = {n: getattr(lib, n) for n in ("ecuio_session_operation_start_from",
                                              "ecuio_session_operation_restore",
                                              "ecuio_session_operation_flash_file")}
        for n, real in reals.items():
            setattr(lib, n, lambda h, q, *rest, real=real:
                    asked.append(q._obj.candidate) or real(h, q, *rest))
        try:
            for what, image in picks:
                asked.clear()
                with pytest.raises(havne.Error) as unlisted:
                    s.recover(FLASH, kit["folder"], candidate=1, same_car=True, **image,
                              **WORDS)
                assert asked == [1], (what, asked)
                assert "no such candidate journal" in unlisted.value.detail, (
                    what, unlisted.value.detail)
        finally:
            for n, real in reals.items():
                setattr(lib, n, real)
        with pytest.raises(havne.Error) as unnamed:
            s.recover(FLASH, kit["folder"], kit["copy"], candidate=k.index, same_car=True,
                      **WORDS)
        assert unnamed.value.name == "INVALID_ARGUMENT", unnamed.value.detail
        assert "only with its own image or the restore file it names" in unnamed.value.detail
        held = s.recovery_candidates(0)[0].recovery
        assert (held.state, held.attempts, held.sectors_written) == (
            k.recovery.state, k.recovery.attempts, k.recovery.sectors_written), held
        run = s.recover(FLASH, kit["folder"], candidate=k.index, same_car=True, **WORDS)
        recovered = run.wait(60)
        assert recovered.end == "recovered", recovered.words


def test_a_picked_candidate_is_recovered_from_the_restore_file_it_names(kit, tmp_path):
    own = tmp_path / "own.bin"
    mine = bytearray(kit["raw"].read_bytes())
    mine[0] ^= 0x01
    own.write_bytes(bytes(mine))
    sha = hashlib.sha256(own.read_bytes()).hexdigest()
    memory = tmp_path / "module.bin"
    kit["env"].setenv("ECUIO_FAKE_FLASH_MEMORY", str(memory))

    def begun(s):
        try:
            return s.flash(FLASH, kit["folder"], own_restore=own, **WORDS)
        except havne.Error as e:
            assert e.status == havne.c.ECUIO_ERR_TOO_SOON, e
            return None

    with fake(kit, "silent", identify="1") as s:
        stopped = until("the car's VIN is read", lambda: begun(s)).wait(60)
        assert stopped.end == "recovery_needed", stopped.words
    def kept():
        return memory.read_bytes() if memory.exists() else b""

    held = kept()
    with fake(kit, "1,boot", identify="1", ECUIO_FAKE_NO_VIN="1") as s:
        k = until("the candidate is listed", lambda: s.recovery_candidates(0))[0]

        def pick(**words):
            try:
                return ("started", s.recover(FLASH, kit["folder"], own, raw=True, sha256=sha,
                                             candidate=k.index, **words, **WORDS))
            except havne.Error as e:
                return None if e.status == havne.c.ECUIO_ERR_TOO_SOON else e

        refused = until("the VIN is given up", pick)
        assert isinstance(refused, havne.Error), refused
        assert refused.name == "INVALID_ARGUMENT", refused.detail
        assert "confirm this is its car; nothing was sent" in refused.detail
        assert kept() == held, "nothing was sent"
        assert s.recovery_candidates(0)[0].recovery.attempts == k.recovery.attempts
        picked = pick(same_car=True)
        assert isinstance(picked, tuple), picked
        recovered = picked[1].wait(60)
        assert recovered.end == "recovered", recovered.words
        assert bytes(mine) in kept(), "the restore file's bytes"


CANCELS = [
    ("before the floor", "unlocking", None, "canceled", 0),
    ("past the floor", "writing", "past the point of no return: the write runs to its end",
     "written", 2),
]
PACED = {"ECUIO_FAKE_PENDING": "1", "ECUIO_FAKE_REPLY_DELAY_MS": "300"}
SLOW = dict(PACED, ECUIO_FAKE_SLOW_UNTIL="3602")


@pytest.mark.parametrize("what, phase, refusal, end, sectors", CANCELS,
                         ids=[c[0] for c in CANCELS])
def test_a_cancel_never_cuts_a_write(kit, what, phase, refusal, end, sectors):
    with fake(kit, **SLOW) as s:
        run = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
        until(f"the flash is {phase}", lambda: run.state().phase == phase)
        if refusal is None:
            run.cancel()
        else:
            with pytest.raises(havne.Error) as refused:
                run.cancel()
            assert refused.value.name == "IN_USE"
            assert refusal in refused.value.detail
        done = run.wait(60)
        assert (done.end, done.sectors_done) == (end, sectors), done.words
        assert [r.state for r in s.recoveries()] == ["none"]


SIDE_READS = [("read_dids", lambda s: s.read_dids([0xF186])),
              ("read_monitors", lambda s: s.read_monitors())]


@pytest.mark.parametrize("phase", [None, "unlocking", "writing"],
                         ids=["armed", "before the first erase", "past the first erase"])
def test_a_side_read_is_refused_while_a_run_holds_the_module(kit, phase):
    with fake(kit, **SLOW) as s:
        run = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
        if phase is not None:
            until(f"the flash is {phase}", lambda: run.state().phase == phase)
        for name, read in SIDE_READS:
            with pytest.raises(havne.Error) as refused:
                read(s)
            assert refused.value.name == "IN_USE", name
            assert "a run is under way" in refused.value.detail, name
        done = run.wait(60)
        assert done.end == "written", done.words
        assert s.read_dids([0xF186]) > 0, "the ended run's session takes it"


def press_ctrl_c(monkeypatch, phase=None, fresh=None):
    from havne import _operation

    state, floor, short = (_operation.Operation.state, _operation._past_floor,
                           _operation._short_of_question)
    pressed, held, seen = [], [], []

    def first(op):
        s = state(op)
        seen.append(s.phase)
        if s.phase == phase and not pressed:
            pressed.append(s)
            raise KeyboardInterrupt
        if s.phase == fresh and len(pressed) == 1:
            pressed.append(s)
            signal.raise_signal(signal.SIGINT)
        return s

    def hold(check):
        def again(handle):
            still = check(handle)
            held.extend([still] if still else [])
            if still and len(held) == 2:
                signal.raise_signal(signal.SIGINT)
            return still
        return again

    monkeypatch.setattr(_operation.Operation, "state", first)
    monkeypatch.setattr(_operation, "_short_of_question", hold(short))
    if phase is None:
        monkeypatch.setattr(_operation, "_past_floor", hold(floor))
    return seen


HELD = "waits for the run's end: past the point of no return"
QUESTION = {"flash": "helper,bare", "plugin": "closing", "ECUIO_FAKE_KERNEL": "1",
            "ECUIO_FAKE_RESET_SILENT_MS": "150", **PACED, "ECUIO_FAKE_SLOW_UNTIL": "3602:2"}


@contextlib.contextmanager
def asking(kit, key_off_ms=None):
    if key_off_ms is None:
        kit["env"].delenv("ECUIO_FAKE_KEY_OFF_MS", raising=False)
    with fake(kit, **QUESTION, **({} if key_off_ms is None
                                  else {"ECUIO_FAKE_KEY_OFF_MS": key_off_ms})) as s:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", UserWarning)
            run = s.flash(FLASH, kit["folder"], own_restore=True, may_clear=True, **WORDS)
        yield s, run


STOPS = [s for s in ("SIGINT", "SIGTERM", "SIGBREAK") if hasattr(signal, s)]


@pytest.mark.parametrize("stop", STOPS)
def test_a_held_stop_keeps_a_ctrl_c_and_a_warning_raised_as_an_error(monkeypatch, stop):
    from havne import _ecuio as e, _operation

    answers = [e.ECUIO_ERR_IN_USE] * 4 + [e.ECUIO_OK]
    sent = getattr(signal, stop)
    before = signal.getsignal(sent)

    class Core:
        def ecuio_session_operation_cancel_clean(self, handle):
            if len(answers) == 3:
                signal.raise_signal(sent)
            return answers.pop(0) if answers else e.ECUIO_OK

        def ecuio_session_get_operation(self, handle, state):
            state._obj.end = e.ECUIO_OPERATION_END_WRITTEN
            return e.ECUIO_OK

    monkeypatch.setattr(_operation, "lib", Core())
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        held = _operation.hold_to_end(None, "the stop", poll_s=0)
    assert answers == []
    if sent == signal.SIGINT:
        assert isinstance(held, KeyboardInterrupt)
    else:
        assert isinstance(held, SystemExit) and held.code == 128 + sent
    assert signal.getsignal(sent) == before


@pytest.mark.parametrize("phase, end, sectors", [("unlocking", "canceled", 0),
                                                 ("writing", "written", 2)],
                         ids=["before the floor", "past the floor"])
def test_ctrl_c_in_wait_stops_a_flash_only_before_its_first_erase(kit, monkeypatch, phase,
                                                                   end, sectors):
    with asking(kit, "3000") as (s, run):
        seen = press_ctrl_c(monkeypatch, phase)
        with warnings.catch_warnings(record=True) as said, pytest.raises(KeyboardInterrupt):
            run.wait(60)
        assert [HELD in str(w.message) for w in said] == ([True] if sectors else [])
        done = run.state() if sectors else run.wait(60)
        assert (done.end, done.sectors_done) == (end, sectors), done.words
        assert ("ignition_off" in seen) == bool(sectors), seen
        assert [r.state for r in s.recoveries()] == ["none"]


def test_a_fresh_ctrl_c_at_the_ignition_off_question_stops_it(kit, monkeypatch):
    with asking(kit) as (s, run):
        press_ctrl_c(monkeypatch, "writing", fresh="ignition_off")
        with pytest.warns(havne.WriteHeldWarning), pytest.raises(KeyboardInterrupt):
            run.wait(60)
        done = run.state()
        assert (done.end, done.sectors_done) == ("written", 2), done.words


def erase_out(s):
    return (s.checks & havne.c.ECUIO_OPERATION_CHECK_PAST_FLOOR and
            not s.checks & havne.c.ECUIO_OPERATION_CHECK_ERASED)


def test_a_timeout_leaves_the_run_going_and_past_the_first_erase_raises_at_its_end(kit):
    with fake(kit, **SLOW) as s:
        run = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
        until("the flash is unlocking", lambda: run.state().phase == "unlocking")
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            with pytest.raises(TimeoutError, match="still unlocking"):
                run.wait(0)
        until("the first erase is out, unanswered", lambda: erase_out(run.state()))
        with pytest.warns(havne.WriteHeldWarning, match=HELD), \
                pytest.raises(TimeoutError, match=r"waited for its end \(written, 2 of 2"):
            run.wait(0)


def written_journal(kit):
    from havne import _ecuio as e
    from havne._core import lib

    journal = e.ecuio_journal_entry_t()
    journal.struct_size = ctypes.sizeof(journal)
    assert lib.ecuio_journal_get(str(kit["folder"]).encode(), 0,
                                 ctypes.byref(journal)) == e.ECUIO_OK
    return (journal.state, journal.sectors_written) == (havne.c.ECUIO_JOURNAL_DONE, 2)


def test_leaving_the_session_past_the_first_erase_waits_for_the_write(kit, monkeypatch):
    with pytest.warns(havne.WriteHeldWarning, match="the session's close " + HELD), \
            pytest.raises(KeyboardInterrupt):
        with fake(kit, **SLOW) as s:
            run = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
            until("the flash is writing", lambda: run.state().phase == "writing")
            press_ctrl_c(monkeypatch)
    assert written_journal(kit)


def test_a_ctrl_c_held_by_a_collected_sessions_close_is_raised_after_it(kit, monkeypatch):
    s = started(kit, **SLOW)
    run = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
    until("the flash is writing", lambda: run.state().phase == "writing")
    press_ctrl_c(monkeypatch)
    with pytest.warns(havne.WriteHeldWarning, match="the session's close " + HELD),             pytest.raises(KeyboardInterrupt):
        del s, run
        gc.collect()
        until("the held Ctrl+C is raised", lambda: False)
    assert written_journal(kit)


STARTED = """
import atexit, signal, sys, threading, time
atexit.register(print, "the first registered handler ran", flush=True)
import havne
plugin, store, folder, uri, phase, stop = sys.argv[1:]
s = havne.Session(uri, plugin=havne.Plugin(plugin))
with havne.ConsentStore(store) as c:
    s.apply_consent(c)
s.journal_folder(folder)
s.start()
while s.conversation("pcm").state != "talking":
    time.sleep(0.05)
run = s.flash("flash-code", folder, own_restore=True, parked=True, battery_support=True,
              may_unlock=True)
"""
TERMINATE = STARTED + """
def reached(s):
    if phase != "erase_out":
        return s.phase == phase
    c = havne.c
    return (s.checks & c.ECUIO_OPERATION_CHECK_PAST_FLOOR and
            not s.checks & c.ECUIO_OPERATION_CHECK_ERASED)
def send():
    while not reached(run.state()):
        time.sleep(0.01)
    threading.Thread(target=time.sleep, args=(4,), daemon=False).start()
    signal.raise_signal(getattr(signal, stop))
threading.Thread(target=send, daemon=True).start()
run.wait(60)
print("not ended")
"""
AT_EXIT = STARTED + """
while run.state().phase != phase:
    time.sleep(0.01)
sent = getattr(signal, stop)
before = signal.getsignal(sent)
def send():
    while signal.getsignal(sent) is before:
        time.sleep(0.01)
    signal.raise_signal(sent)
threading.Thread(target=send, daemon=True).start()
sys.exit(7)
"""


def spawn(kit, script, phase, stop):
    package = os.path.dirname(os.path.dirname(havne.__file__))
    for knob, value in {"ECUIO_FAKE_FLASH": "1", "PYTHONPATH": package,
                        **(PACED if phase == "erase_out" else SLOW)}.items():
        kit["env"].setenv(knob, value)
    uri = f"j2534://{FAKE.replace(os.sep, '/')}?identify=0&diagnose=0"
    return subprocess.run([sys.executable, "-c", script, str(kit["file"]),
                           str(kit["store"]), str(kit["folder"]), uri, phase, stop],
                          capture_output=True, text=True, timeout=120)


def journal_state(kit):
    from havne import _ecuio as e
    from havne._core import lib

    journal = e.ecuio_journal_entry_t()
    journal.struct_size = ctypes.sizeof(journal)
    if lib.ecuio_journal_get(str(kit["folder"]).encode(), 0,
                             ctypes.byref(journal)) != e.ECUIO_OK:
        return None
    return journal.state


ENDING = [s for s in ("SIGTERM", "SIGBREAK", "SIGHUP", "SIGQUIT") if hasattr(signal, s)]


@pytest.mark.parametrize("stop", ENDING)
@pytest.mark.parametrize("phase", ["unlocking", "erase_out"])
def test_a_terminate_signal_stops_a_flash_before_its_first_erase_and_is_held_past_it(
        kit, stop, phase):
    done = spawn(kit, TERMINATE, phase, stop)
    assert "not ended" not in done.stdout, done.stderr
    assert done.returncode == 128 + getattr(signal, stop), done.stderr
    if phase == "erase_out":
        assert "WriteHeldWarning" in done.stderr and written_journal(kit), done.stderr
    else:
        assert "WriteHeldWarning" not in done.stderr
        assert journal_state(kit) in (None, havne.c.ECUIO_JOURNAL_READY), done.stderr


def test_a_terminate_signal_held_by_the_close_at_exit_is_not_sent_again(kit):
    done = spawn(kit, AT_EXIT, "writing", "SIGTERM")
    assert done.returncode == 7, done.stderr
    assert "the first registered handler ran" in done.stdout, done.stderr
    assert "WriteHeldWarning" in done.stderr and written_journal(kit), done.stderr


def test_a_close_past_the_first_erase_skips_the_ignition_off_question(kit):
    with asking(kit) as (s, run):
        until("the flash is writing", lambda: run.state().phase == "writing")
        closing = threading.Thread(target=s.close, daemon=True)
        closing.start()
        closing.join(60)
        assert not closing.is_alive(), "the close waited on the ignition-off question"
    assert written_journal(kit)


def test_a_dump_saves_a_copy_its_clear_confirmed_and_cancel_asks_the_run_to_stop(tmp_path):
    writer = os.environ.get("HAVNE_DUMP_FIXTURE")
    if not writer:
        skip_or_fail("no cli_dump_fixture (HAVNE_DUMP_FIXTURE)")
    havne_cli()
    plain = tmp_path / "plain.json"
    assert subprocess.run([writer, str(plain), str(tmp_path / "k.json"),
                           str(tmp_path / "c.json")]).returncode == 0
    manifest = json.loads(plain.read_text(encoding="utf-8"))
    for plan in manifest["operations"]:
        plan["closing"] = [{"request": "14 FF FF FF"}]
    plain.write_text(json.dumps(manifest), encoding="utf-8")
    plugin = havne.Plugin(str(plain))
    folder = tmp_path / "backups"
    folder.mkdir()
    emu = Emulator("mock://sim?values=parked")
    try:
        with havne.ConsentStore(tmp_path / "consent.json") as store, \
                havne.Session(emu.uri(plugin.id), plugin=plugin) as s:
            store.give(plugin, plugin.terms)
            s.apply_consent(store)
            s.start()
            until("the module's conversation talks",
                  lambda: s.conversation("pcm").state == "talking")
            with pytest.raises(havne.Error) as unconfirmed:
                s.dump("copy", folder, parked=True, may_unlock=True)
            assert "confirm the clear first" in unconfirmed.value.detail
            words = {"parked": True, "may_unlock": True, "may_clear": True}
            dump = s.dump("copy", folder, **words)
            saved = dump.wait(60)
            assert saved.end == "saved" and (folder / saved.name).is_file(), saved.words
            assert dump.codes() == [], saved.words
            run = s.dump("copy", folder, **words)
            run.cancel()
            assert run.wait(60).end == "canceled"
    finally:
        emu.close()
    assert sorted(os.listdir(folder)) == [saved.name]


@pytest.mark.parametrize("checks, verified", [(0x400000, True), (0xFFFFFFFF ^ 0x400000, False),
                                              (0, False), (0xFFFFFFFF, True)])
def test_verified_is_the_read_back_bit_alone(monkeypatch, checks, verified):
    from havne import _ecuio as e, _operation

    class Core:
        def ecuio_session_get_operation(self, handle, state):
            state._obj.checks = checks
            return e.ECUIO_OK

    class Owner:
        def _handle(self):
            return None

    monkeypatch.setattr(_operation, "lib", Core())
    assert _operation.Operation(Owner()).state().verified is verified


def test_a_caused_code_reads_as_havne_cli_writes_it(monkeypatch):
    from havne import _ecuio as e, _operation

    codes = [(e.ECUIO_OPERATION_CODE_LEFT, e.ECUIO_OPERATION_CODE_CLEAR_UNKNOWN),
             (e.ECUIO_OPERATION_CODE_SILENT_AFTER, 0),
             (e.ECUIO_OPERATION_CODE_LEFT, e.ECUIO_OPERATION_CODE_SET_AGAIN)]

    class Core:
        def ecuio_session_get_operation(self, handle, state):
            state._obj.codes = len(codes)
            return e.ECUIO_OK

        def ecuio_session_get_operation_code(self, handle, i, code):
            c = code._obj
            c.rx, c.dtc, c.status = 0x608, 0xC12187, 9
            c.outcome, c.flags = codes[i]
            return e.ECUIO_OK

    class Owner:
        def _handle(self):
            return None

    monkeypatch.setattr(_operation, "lib", Core())
    assert _operation.Operation(Owner()).codes() == [
        havne.OperationCode(0x608, "U0121-87", "left", False, 9, True, False),
        havne.OperationCode(0x608, None, "not_read_after", False, 9, False, False),
        havne.OperationCode(0x608, "U0121-87", "left", False, 9, False, True)]
