import _thread
import contextlib
import ctypes
import hashlib
import os
import signal
import sys
import threading
import time
import warnings
import weakref
from collections import namedtuple

from . import _ecuio as e
from ._core import check, lib, text, utf8
from .errors import Error, RunEnded, recover_next
from .lookup import dtc_format_uds

class OperationState(namedtuple("OperationState", "generation operation phase end reading "
                                "step nrc bytes_done bytes_total differ_offset name words "
                                "volts_mv volts_min_mv checks waiting_ms rpm kmh sectors "
                                "sectors_done verified")):
    """A run as it stands: phase and end in words ("writing", "written";
    end "none" while it runs), name the saved copy's, words why it ended,
    checks the ECUIO_OPERATION_CHECK_* bits, verified True when a write was
    read back whole (ECUIO_OPERATION_CHECK_READ_BACK)"""

    __slots__ = ()

    def check_names(self):
        """The checks set, in words: havne-cli's ("no_battery_support" for
        ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT), lowest bit first, its
        kDumpWarnings' bits alone, the phase bits among them; the bits that
        say a reading is in (rpm, kmh, volts, volts_from_ecu) are no check
        and left out; a bit the package doesn't know (a newer core's) as
        its hex"""
        known = _READING_BITS
        out = []
        for bit, name in _CHECK_NAMES:
            known |= bit
            if self.checks & bit:
                out.append(name)
        rest = self.checks & ~known & 0xFFFFFFFF
        return out + [hex(1 << i) for i in range(32) if rest & (1 << i)]


class OperationWarning(UserWarning):
    """A check of an ended run that havne-cli warns on (its kDumpWarnings,
    the erase and write phases aside): check the check's word, the text
    havne-cli's words, dfi_claimed's "(dfi XX)" the plan's first step's
    byte as havne-cli reads it (00 where that step is no download), left
    out for a session made with no plugin. Operation.result() warns each,
    at every call; wait() warns none"""

    def __init__(self, check, words):
        super().__init__(words)
        self.check = check


def _volts(mv):
    return f"{mv // 1000}.{(mv % 1000) // 100}"


def _warning_words(bit, s, write, dfi=None):
    read = bool(s.checks & e.ECUIO_OPERATION_CHECK_VOLTS)
    said = "" if dfi is None else f" (dfi {dfi:02X})"
    if bit == e.ECUIO_OPERATION_CHECK_VOLTS_LOW:
        return (f"the battery is at {_volts(s.volts_mv)} V: keep a charger on" if read
                else "the battery is low: keep a charger on")
    if bit == e.ECUIO_OPERATION_CHECK_VOLTS_HIGH:
        return (f"the supply is at {_volts(s.volts_mv)} V: check the charger" if read
                else "the supply is high: check the charger")
    if bit == e.ECUIO_OPERATION_CHECK_VOLTS_SAG:
        return (f"the battery is at {_volts(s.volts_min_mv)} V: the car may not start" if read
                else "the battery sagged: the car may not start")
    if bit == e.ECUIO_OPERATION_CHECK_DFI_CLAIMED:
        return (f"the image is sent packed as the plugin states{said}; Havne can't check it"
                if write else f"the helper is sent in the data format the plugin states{said}; "
                "Havne cannot check its contents")
    if bit == e.ECUIO_OPERATION_CHECK_MOVING:
        return (f"the vehicle is moving ({s.kmh} km/h)" +
                ("" if write else ": a dump belongs on a parked vehicle"))
    return _WARNING_WORDS[bit]


_WARNING_WORDS = {
    e.ECUIO_OPERATION_CHECK_IDENT_UNREAD:
        "an identifier went unanswered after the module's session was left",
    e.ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE:
        "this computer may sleep during the run: keep it awake",
    e.ECUIO_OPERATION_CHECK_ON_BATTERY: "this computer is on battery: keep it on mains power",
    e.ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION:
        "the copy was made by another version of the plugin: check that its plan still fits",
    e.ECUIO_OPERATION_CHECK_IDENT_UNCHECKED:
        "Havne couldn't check that this image belongs to this module",
    e.ECUIO_OPERATION_CHECK_IDENT_MATCHED: "the module's identification matches the image's",
    e.ECUIO_OPERATION_CHECK_OWN_RESTORE: "you hold your own restore: every sector is written",
    e.ECUIO_OPERATION_CHECK_CODES_CAUSED: "the run set new trouble codes: the end names them",
    e.ECUIO_OPERATION_CHECK_CODES_LEFT:
        "a trouble code the run set is still stored: clear it, or turn the ignition off and "
        "on and read the codes again",
    e.ECUIO_OPERATION_CHECK_CODES_UNREAD: "a module's codes couldn't be read after the run",
    e.ECUIO_OPERATION_CHECK_NOT_RESTARTED:
        "the module didn't restart after its closing routine: turn the ignition off and on, "
        "then read the codes",
    e.ECUIO_OPERATION_CHECK_NOT_PARKED:
        "the vehicle was not said to be parked: park it, ignition on, engine off by the key",
    e.ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT:
        "no battery support was confirmed: connect a charger in its power-supply mode",
    e.ECUIO_OPERATION_CHECK_READ_BACK: "every byte written was read back and equals the image",
    e.ECUIO_OPERATION_CHECK_ENGINE_UNCONFIRMED:
        "engine-off not confirmed: no engine module answered",
}
# trap: havne-cli's kDumpWarnings order, its phase bits (erased, wrote, past_floor) left out
_WARNED = (e.ECUIO_OPERATION_CHECK_VOLTS_LOW, e.ECUIO_OPERATION_CHECK_VOLTS_HIGH,
           e.ECUIO_OPERATION_CHECK_VOLTS_SAG, e.ECUIO_OPERATION_CHECK_IDENT_UNREAD,
           e.ECUIO_OPERATION_CHECK_NOT_HELD_AWAKE, e.ECUIO_OPERATION_CHECK_ON_BATTERY,
           e.ECUIO_OPERATION_CHECK_DFI_CLAIMED, e.ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION,
           e.ECUIO_OPERATION_CHECK_IDENT_UNCHECKED, e.ECUIO_OPERATION_CHECK_IDENT_MATCHED,
           e.ECUIO_OPERATION_CHECK_OWN_RESTORE, e.ECUIO_OPERATION_CHECK_CODES_CAUSED,
           e.ECUIO_OPERATION_CHECK_CODES_LEFT, e.ECUIO_OPERATION_CHECK_CODES_UNREAD,
           e.ECUIO_OPERATION_CHECK_NOT_RESTARTED, e.ECUIO_OPERATION_CHECK_NOT_PARKED,
           e.ECUIO_OPERATION_CHECK_MOVING, e.ECUIO_OPERATION_CHECK_NO_BATTERY_SUPPORT,
           e.ECUIO_OPERATION_CHECK_READ_BACK, e.ECUIO_OPERATION_CHECK_ENGINE_UNCONFIRMED)
_PHASE_BITS = (e.ECUIO_OPERATION_CHECK_ERASED, e.ECUIO_OPERATION_CHECK_WROTE,
               e.ECUIO_OPERATION_CHECK_PAST_FLOOR)
# trap: a reading is in, not a check: known, so never named nor shown as hex
_READING_BITS = (e.ECUIO_OPERATION_CHECK_RPM | e.ECUIO_OPERATION_CHECK_KMH |
                 e.ECUIO_OPERATION_CHECK_VOLTS | e.ECUIO_OPERATION_CHECK_VOLTS_FROM_ECU)
_CONSTANT_OF = {getattr(e, n): n for n in dir(e)
                if n.startswith("ECUIO_OPERATION_CHECK_") and isinstance(getattr(e, n), int)}
_CHECK_NAMES = sorted((bit, _CONSTANT_OF[bit][len("ECUIO_OPERATION_CHECK_"):].lower())
                      for bit in _WARNED + _PHASE_BITS)
_NAME_OF = dict(_CHECK_NAMES)
_GOOD_ENDS = ("saved", "written", "recovered")

OperationCode = namedtuple("OperationCode",
                           "rx_id code outcome module_cleared status clear_unknown "
                           "set_again")
OperationCode.__doc__ = ("A code the run caused, or one a module held before its whole "
                         "clear: code as \"U0121-87\" (None for a module not read after "
                         "or not judged), outcome \"cleared\", \"left\", \"no_consent\", "
                         "\"not_read_after\", \"not_judged\" or \"stored\", status the "
                         "code's status byte, clear_unknown True when a clear may have "
                         "gone out and no read after it settled whether, set_again True "
                         "for a code the run cleared that the read after every module's "
                         "clear found set again (left, not cleared again)")

Recovery = namedtuple("Recovery", "rx_id state flags attempts operation sectors "
                      "sectors_written words image")
Recovery.__doc__ = ("A module's recovery: state \"none\", \"needed\", \"unreadable\", "
                    "\"recovered\" or \"unknown\" (no journal folder set and no write of "
                    "this session known on the module, so an earlier session's journal "
                    "was never read: not \"none\"); operation the plan's index (None for "
                    "none); image the copy's name or the file's SHA-256 a recovery writes "
                    "back")

Candidate = namedtuple("Candidate", "index journal vin utc pins part hardware ecu_name "
                       "file recovery")
Candidate.__doc__ = ("A journal the car's VIN can't place, offered to pick: compare its "
                     "vin, utc, part, hardware, ecu_name and file with the module's "
                     "label before recover(candidate=index); pins the ids it holds")


def _words(prefix):
    return {getattr(e, n): n[len(prefix):].lower() for n in dir(e)
            if n.startswith(prefix) and isinstance(getattr(e, n), int)}


_PHASES = _words("ECUIO_OPERATION_PHASE_")
_ENDS = _words("ECUIO_OPERATION_END_")
_CODE_OUTCOMES = {e.ECUIO_OPERATION_CODE_CLEARED: "cleared",
                  e.ECUIO_OPERATION_CODE_LEFT: "left",
                  e.ECUIO_OPERATION_CODE_NO_CONSENT: "no_consent",
                  e.ECUIO_OPERATION_CODE_SILENT_AFTER: "not_read_after",
                  e.ECUIO_OPERATION_CODE_NOT_JUDGED: "not_judged",
                  e.ECUIO_OPERATION_CODE_STORED: "stored"}
_PAST_FLOOR_WORDS = ("past the point of no return: the write runs to its end; recover the "
                     "module if it fails")
_END_HOLD_TITLE = "Havne"
_END_HOLD_WORDS = "Havne is writing to a module. Stopping now would leave it half written."
_RECOVERY_STATES = {e.ECUIO_RECOVERY_NONE: "none", e.ECUIO_RECOVERY_NEEDED: "needed",
                    e.ECUIO_RECOVERY_UNREADABLE: "unreadable",
                    e.ECUIO_RECOVERY_RECOVERED: "recovered"}


def _flags(parked, battery_support, may_unlock, may_clear, clear_caused):
    return ((e.ECUIO_OPERATION_PARKED if parked else 0) |
            (e.ECUIO_OPERATION_BATTERY_SUPPORT if battery_support else 0) |
            (e.ECUIO_OPERATION_MAY_UNLOCK if may_unlock else 0) |
            (e.ECUIO_OPERATION_MAY_CLEAR if may_clear else 0) |
            (e.ECUIO_OPERATION_MAY_CLEAR_CAUSED if clear_caused else 0))


def _past_floor(handle):
    """Asks the run to stop: True when core refuses, the run being a flash
    past its first erase, which runs to its end"""
    return lib.ecuio_session_operation_cancel_clean(handle) == e.ECUIO_ERR_IN_USE


def _hold_end(handle):
    """Before a write's start: asks core to refuse Windows' sign-out or
    shutdown while the run is past its first erase, and to stop the run
    before it (ecuio_session_hold_end); any thread, dropped by the session's
    close. Elsewhere core has none and the terminate signals hold"""
    lib.ecuio_session_hold_end(handle, utf8(_END_HOLD_TITLE), utf8(_END_HOLD_WORDS))


class WriteHeldWarning(UserWarning):
    """A stop or a session's close held until a flash past its first erase
    had ended"""


def _run_state(handle):
    s = e.ecuio_operation_state_t()
    s.struct_size = ctypes.sizeof(s)
    check(lib.ecuio_session_get_operation(handle, ctypes.byref(s)),
          "ecuio_session_get_operation")
    return s


def _running(handle):
    return _run_state(handle).end == e.ECUIO_OPERATION_END_NONE


def _seen_past_floor(handle):
    """A flash past its first erase, read without asking the run to stop"""
    return bool(_run_state(handle).checks & e.ECUIO_OPERATION_CHECK_PAST_FLOOR)


def _short_of_question(handle):
    s = _run_state(handle)
    return (s.end == e.ECUIO_OPERATION_END_NONE and
            s.phase != e.ECUIO_OPERATION_PHASE_IGNITION_OFF)


def _say_held(before, stacklevel):
    """The hold's warning, shown at every hold: a registry of its own, so
    the filters' ignore and error still apply but no earlier one hides it"""
    try:
        caller = sys._getframe(stacklevel)
    except ValueError:
        caller = sys._getframe(1)
    warnings.warn_explicit(f"{before} waits for the run's end: {_PAST_FLOOR_WORDS}",
                           WriteHeldWarning, caller.f_code.co_filename, caller.f_lineno,
                           registry={})


_ENDING = tuple(getattr(signal, n) for n in ("SIGTERM", "SIGBREAK", "SIGHUP", "SIGQUIT")
                if hasattr(signal, n))
_live = {}


class _Ended(SystemExit):
    """A terminate signal (SIGTERM, SIGHUP, SIGQUIT, Windows' Ctrl+Break)
    taken while a run goes, raised so that the session's close stops the
    run before a flash's first erase and holds the write to its end past
    it; the exit code 128 and the signal's number, as a shell gives a
    signal's end"""

    def __init__(self, signum):
        super().__init__(128 + signum)
        self.signum = signum


def _stop_running():
    """Asks each live session's run to stop (past a flash's first erase core
    refuses); True when a run was going"""
    going = False
    for h in list(_live.values()):
        try:
            s = _run_state(h)
        except Error:
            continue
        if s.generation != 0 and s.end == e.ECUIO_OPERATION_END_NONE:
            going = True
            _past_floor(h)
    return going


def _on_ending(signum, frame):
    if _stop_running():
        raise _Ended(signum)
    _ending_to_default()
    signal.raise_signal(signum)


def _ending_to_default():
    if threading.current_thread() is threading.main_thread():
        for n in _ENDING:
            if signal.getsignal(n) is _on_ending:
                signal.signal(n, signal.SIG_DFL)


def own_session(handle):
    """A live session: the terminate signals' default, where it stands,
    becomes a handler that ends the process as before unless a run goes,
    then raises _Ended for the session's close"""
    _live[id(handle)] = handle
    if threading.current_thread() is threading.main_thread():
        for n in _ENDING:
            if signal.getsignal(n) == signal.SIG_DFL:
                signal.signal(n, _on_ending)


def drop_session(handle):
    _live.pop(id(handle), None)
    if not _live:
        _ending_to_default()


def _keep_stops(pressed):
    """Python's own Ctrl+C handler, and a terminate signal's default or
    own_session's, swapped for ones that keep the press; a script's own
    handler, or one set outside Python, stays. Returns what to restore"""
    if threading.current_thread() is not threading.main_thread():
        return []
    swapped = []
    for n, ours in ([(signal.SIGINT, (signal.default_int_handler,))] +
                    [(n, (signal.SIG_DFL, _on_ending)) for n in _ENDING]):
        was = signal.getsignal(n)
        if not any(was is h or was == h for h in ours):
            continue
        try:
            signal.signal(n, lambda signum, _: pressed.append(
                KeyboardInterrupt() if signum == signal.SIGINT else _Ended(signum)))
        except (ValueError, OSError):
            continue
        swapped.append((n, was))
    return swapped


@contextlib.contextmanager
def keeping_stops():
    """Yields a list that gets each Ctrl+C or terminate signal pressed
    inside the block, never raised there (_keep_stops), so a close's steps
    all run; the handlers come back after. Inside another such block it
    leaves the outer one's in place and the outer list gets the presses"""
    pressed = []
    swapped = _keep_stops(pressed)
    try:
        yield pressed
    finally:
        for n, was in swapped:
            signal.signal(n, was)


def _in_close(frame):
    while frame is not None:
        if (frame.f_code is weakref.finalize.__call__.__code__ or
                frame.f_code.co_name == "_close_session" and
                frame.f_globals.get("__name__") == "havne.session"):
            return True
        frame = frame.f_back
    return False


def _after_close(signum):
    main = sys._current_frames().get(threading.main_thread().ident)
    while _in_close(main):
        time.sleep(0.001)
        main = sys._current_frames().get(threading.main_thread().ident)
    _thread.interrupt_main(signum)


def keep_after(held):
    """A Ctrl+C or terminate signal a finalizer's close held, sent again
    once the finalizer has returned, as if sent then (a finalizer can
    raise nothing, and the main thread takes a signal sent inside it
    there); with the default handler back, the signal ends the process"""
    signum = getattr(held, "signum", signal.SIGINT)
    was = signal.getsignal(signum)
    if was == signal.SIG_DFL:
        signal.raise_signal(signum)
    elif callable(was):
        threading.Thread(target=_after_close, args=(signum,), daemon=True).start()


def hold_to_end(handle, before, poll_s=0.05, stacklevel=2, to_question=False):
    """Holds a flash past its first erase (core refusing its stop), said
    in a WriteHeldWarning. A close (to_question False) asks again each
    poll, so once the write is whole the stop is taken and the run ends
    without its ignition-off question: the person is leaving, and the
    codes the write set stay. A stop in wait() (to_question True, core
    already refused it) asks nothing more and holds only until the run
    is at its ignition-off question or has ended. A Ctrl+C, a terminate
    signal, or the warning raised as an error, is kept meanwhile, never a
    stop, and returned for the caller to raise; None when nothing was"""
    pressed, held, said = [], None, False
    swapped = _keep_stops(pressed)
    try:
        if not to_question and not _past_floor(handle):
            return pressed[0] if pressed else None
        while (_short_of_question(handle) if to_question
               else _past_floor(handle) or _running(handle)):
            try:
                if not said:
                    said = True
                    _say_held(before, stacklevel + 1)
                time.sleep(poll_s)
            except (KeyboardInterrupt, Warning) as again:
                held = held or again
    finally:
        for n, was in swapped:
            signal.signal(n, was)
    return pressed[0] if pressed else held


def _plan_rx(session, index):
    """The rx_id of the module the plan runs on (havne-cli's plan_channel
    answers it); None where the plugin or the plan can't be read"""
    plugin = getattr(session, "_plugin", None)
    if plugin is None:
        return None
    op = e.ecuio_plugin_operation_t()
    op.struct_size = ctypes.sizeof(op)
    if lib.ecuio_plugin_operation(plugin._handle, index, ctypes.byref(op)) != e.ECUIO_OK:
        return None
    return op.rx_id


def _sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


class Operation:
    """A run of a plan in a session: state() as it stands, wait() for its
    end, result() for its end judged, cancel() to ask it to stop"""

    def __init__(self, session, write=False):
        self._session = session
        self._write = write

    def state(self):
        s = e.ecuio_operation_state_t()
        s.struct_size = ctypes.sizeof(s)
        check(lib.ecuio_session_get_operation(self._session._handle(), ctypes.byref(s)),
              "ecuio_session_get_operation")
        return OperationState(s.generation, s.operation, _PHASES.get(s.phase, str(s.phase)),
                              _ENDS.get(s.end, str(s.end)), getattr(s, "pass"), s.step,
                              s.nrc, s.bytes_done,
                              s.bytes_total, s.differ_offset, text(s.name), text(s.words),
                              s.volts_mv, s.volts_min_mv, s.checks, s.waiting_ms, s.rpm,
                              s.kmh, s.sectors, s.sectors_done,
                              bool(s.checks & e.ECUIO_OPERATION_CHECK_READ_BACK))

    def codes(self):
        """The codes the last run caused, as OperationCode, once it has ended"""
        s = e.ecuio_operation_state_t()
        s.struct_size = ctypes.sizeof(s)
        check(lib.ecuio_session_get_operation(self._session._handle(), ctypes.byref(s)),
              "ecuio_session_get_operation")
        out = []
        for i in range(s.codes):
            c = e.ecuio_operation_code_t()
            c.struct_size = ctypes.sizeof(c)
            check(lib.ecuio_session_get_operation_code(self._session._handle(), i,
                                                       ctypes.byref(c)),
                  "ecuio_session_get_operation_code")
            outcome = _CODE_OUTCOMES.get(c.outcome, str(c.outcome))
            code = (None if outcome in ("not_read_after", "not_judged")
                    else dtc_format_uds(c.dtc))
            out.append(OperationCode(c.rx, code, outcome,
                                     bool(c.flags & e.ECUIO_OPERATION_CODE_MODULE_CLEARED),
                                     c.status,
                                     bool(c.flags & e.ECUIO_OPERATION_CODE_CLEAR_UNKNOWN),
                                     bool(c.flags & e.ECUIO_OPERATION_CODE_SET_AGAIN)))
        return out

    def _until_end(self, timeout_s, poll_s):
        end = None if timeout_s is None else time.monotonic() + timeout_s
        while True:
            s = self.state()
            if s.end != "none":
                return s
            if end is not None and time.monotonic() > end:
                raise TimeoutError(f"the run is still {s.phase} after {timeout_s} s")
            time.sleep(poll_s)

    def wait(self, timeout_s=None, poll_s=0.05):
        """The state once the run has ended. A Ctrl+C asks the run to stop
        and raises KeyboardInterrupt; timeout_s passing raises TimeoutError
        and leaves the run going. Past a flash's first erase neither stops
        it: a WriteHeldWarning says so, the run goes on through its
        ignition-off question and close (a fresh Ctrl+C at the question
        stops it, as in havne-cli), and the raise comes at the run's end.
        A terminate signal (SIGTERM, SIGHUP, SIGQUIT, Windows' Ctrl+Break)
        raises SystemExit (128 and the signal's number) while the run goes:
        the session's close stops the run before the first erase, and
        holds the write to its end past it"""
        try:
            return self._until_end(timeout_s, poll_s)
        except (KeyboardInterrupt, TimeoutError) as why:
            handle = self._session._handle()
            if isinstance(why, TimeoutError):
                if not _seen_past_floor(handle):
                    raise
            elif not _past_floor(handle):
                raise
            kept = hold_to_end(handle, "the stop", poll_s, to_question=True) or why
        try:
            s = self._until_end(None, poll_s)
        except KeyboardInterrupt as fresh:
            lib.ecuio_session_operation_cancel_clean(self._session._handle())
            s, kept = self._until_end(None, poll_s), fresh
        if not isinstance(kept, TimeoutError):
            raise kept
        raise TimeoutError(f"the run was past its first erase at {timeout_s} s, so the "
                           f"stop waited for its end ({s.end}, {s.sectors_done} of "
                           f"{s.sectors} sectors)") from kept

    def result(self, timeout_s=None, poll_s=0.05):
        """The state once the run has ended saved, written or recovered;
        any other end raises RunEnded with the end, core's words and
        whether recover() is next. It waits as wait() does, each Ctrl+C,
        terminate signal and timeout taken and held alike, and asks
        nothing of the run: it has ended before either is judged. Each
        check havne-cli warns on is first an OperationWarning, at every
        call (a registry of its own, as WriteHeldWarning's). One raised by
        an error filter is raised as it is after a good end; after any
        other end RunEnded is raised from it, so recover_next still says
        what comes next. recover_next is the end's judgment with core's
        recovery of the run's own module, read after the end (recover_next()).
        A timeout_s, Ctrl+C or terminate signal taken with the write held
        to its end (past its first erase, the run ended) gives that end's
        OperationWarnings before the TimeoutError, KeyboardInterrupt or
        SystemExit, which an error filter never hides; one short of the
        first erase, or with the run still going, warns nothing"""
        caller = sys._getframe(1)
        try:
            s = self.wait(timeout_s, poll_s)
        except (TimeoutError, KeyboardInterrupt, SystemExit) as late:
            try:
                s = self.state()
            except Error:
                raise late
            if s.end == "none" or not s.checks & e.ECUIO_OPERATION_CHECK_PAST_FLOOR:
                raise
            try:
                self._warn(s, caller)
            except OperationWarning:
                raise late
            raise
        try:
            self._warn(s, caller)
        except OperationWarning as raised:
            if s.end in _GOOD_ENDS:
                raise
            raise RunEnded(s, self._recovery(s.operation)) from raised
        if s.end in _GOOD_ENDS:
            return s
        raise RunEnded(s, self._recovery(s.operation))

    def recover_next(self):
        """True where the run's module may be part-written, so recover() is
        next: the run's end holds (recovery_needed, check_failed), or core's
        recovery of the module the plan runs on is needed or unreadable; the
        end alone where that recovery can't be read. RunEnded.recover_next
        is this judgment"""
        s = self.state()
        return recover_next(s.end, self._recovery(s.operation))

    def _recovery(self, index):
        """Core's recovery state of the plan's own module, the channel whose
        module answers the plan's rx_id (havne-cli's plan_channel); None
        where the plan or the recovery can't be read"""
        rx_id = _plan_rx(self._session, index)
        if rx_id is None:
            return None
        try:
            modules = self._session.modules
        except Error:
            return None
        for channel, (rx, _) in enumerate(modules):
            if rx != rx_id:
                continue
            r = e.ecuio_module_recovery_t()
            r.struct_size = ctypes.sizeof(r)
            if lib.ecuio_session_get_module_recovery(self._session._handle(), channel,
                                                     ctypes.byref(r)) != e.ECUIO_OK:
                return None
            return _RECOVERY_STATES.get(r.state, str(r.state))
        return None

    def _warn(self, s, caller):
        dfi = (self._dfi(s.operation) if s.checks & e.ECUIO_OPERATION_CHECK_DFI_CLAIMED
               else None)
        for bit in _WARNED:
            if s.checks & bit:
                warnings.warn_explicit(
                    OperationWarning(_NAME_OF[bit], _warning_words(bit, s, self._write, dfi)),
                    OperationWarning, caller.f_code.co_filename, caller.f_lineno,
                    module=caller.f_globals.get("__name__"), registry={},
                    module_globals=caller.f_globals)

    def _dfi(self, index):
        """havne-cli's helper_dfi: the plan's first step's dfi, 0 where that
        step is no download or isn't read; None with no plugin to read"""
        plugin = getattr(self._session, "_plugin", None)
        if plugin is None:
            return None
        step = e.ecuio_plugin_operation_step_t()
        step.struct_size = ctypes.sizeof(step)
        if (lib.ecuio_plugin_operation_step(plugin._handle, index, 0, ctypes.byref(step)) !=
                e.ECUIO_OK or step.kind != e.ECUIO_STEP_DOWNLOAD):
            return 0
        return step.dfi

    def cancel(self):
        """Asks the run to stop; past a flash's first erase an Error (IN_USE),
        and the write runs to its end"""
        try:
            check(lib.ecuio_session_operation_cancel_clean(self._session._handle()),
                  "ecuio_session_operation_cancel_clean")
        except Error as refused:
            if refused.status != e.ECUIO_ERR_IN_USE:
                raise
            raise Error(refused.status, refused.words, _PAST_FLOOR_WORDS,
                        refused.call) from None


class _Run:
    """Session's part for a plugin's plans: dump, flash, restore and recover.
    The person's word for each confirmation is a keyword; nothing asks."""

    _journal = None
    _wrote_to = frozenset()

    def _write_started(self, index):
        # trap: only after core accepted the start; core's slot then holds this run's recovery
        rx = _plan_rx(self, index)
        if rx is not None:
            self._wrote_to = self._wrote_to | {rx}
        return Operation(self, write=True)

    def journal_folder(self, folder):
        """Before start: the folder whose unfinished flash journals the start
        reads into recoveries() (the folder the runs are given); none holds
        its module. Session(journal_folder=) names it at the session's
        making; dump, flash, restore and recover given no folder use it"""
        folder = os.fspath(folder)
        check(lib.ecuio_session_journal_folder(self._handle(), utf8(folder)),
              "ecuio_session_journal_folder")
        self._journal = folder

    def _folder(self, folder):
        if folder is not None:
            return os.fspath(folder)
        if self._journal is None:
            raise ValueError("a run needs its folder: name it, or make the session with "
                             "journal_folder=")
        return self._journal

    def _plan_of(self, plan):
        if isinstance(plan, int):
            return plan
        if self._plugin is None:
            raise ValueError("a plan is named by its id in the plugin: make the session "
                             "with plugin=, or give the plan's index")
        n = ctypes.c_uint32()
        check(lib.ecuio_plugin_operation_count(self._plugin._handle, ctypes.byref(n)),
              "ecuio_plugin_operation_count")
        ids = []
        for i in range(n.value):
            op = e.ecuio_plugin_operation_t()
            op.struct_size = ctypes.sizeof(op)
            check(lib.ecuio_plugin_operation(self._plugin._handle, i, ctypes.byref(op)),
                  "ecuio_plugin_operation")
            if text(op.id) == plan:
                return i
            ids.append(text(op.id))
        raise ValueError(f"the plugin has no plan {plan!r}: " + ", ".join(ids))

    def _dump_plan(self, plan):
        index = self._plan_of(plan)
        if self._plugin is None:
            raise ValueError("a dump checks its plan is a dump plan: make the session "
                             "with plugin=")
        op = e.ecuio_plugin_operation_t()
        op.struct_size = ctypes.sizeof(op)
        check(lib.ecuio_plugin_operation(self._plugin._handle, index, ctypes.byref(op)),
              "ecuio_plugin_operation")
        if op.kind not in (e.ECUIO_OPERATION_KIND_DUMP, e.ECUIO_OPERATION_KIND_KERNEL_READ):
            raise ValueError(f"plan {text(op.id)!r} is a flash: use flash(), restore() "
                             "or recover()")
        return index

    def _request(self, plan, flags, candidate=None):
        q = e.ecuio_operation_request_t()
        q.struct_size = ctypes.sizeof(q)
        q.operation = self._plan_of(plan)
        q.flags = flags
        q.candidate = 0 if candidate is None else candidate
        return q

    def dump(self, plan, folder=None, *, parked=False, battery_support=False, may_unlock=False,
             may_clear=False, clear_caused=False):
        """Starts a dump plan into folder (none: the session's journal
        folder); returns its Operation. A flash plan
        raises ValueError before anything is asked of the module. The run
        clears each module where, by its codes read before and after, it set
        a code: every stored code and freeze frame there goes and its
        emissions readiness monitors start over. A module with no caused
        code is sent no clear.
        clear_caused changes nothing for a dump; flash, restore and recover
        clear alike unless given clear_caused=False"""
        folder = self._folder(folder)
        q = self._request(self._dump_plan(plan),
                          _flags(parked, battery_support, may_unlock, may_clear, clear_caused))
        check(lib.ecuio_session_operation_start(self._handle(), ctypes.byref(q),
                                                utf8(folder)),
              "ecuio_session_operation_start")
        return Operation(self)

    def flash(self, plan, folder=None, *, file=None, sha256=None, own_restore=None,
              own_sha256=None, parked=False, battery_support=False, may_unlock=False,
              may_clear=False, clear_caused=True, same_car=False):
        """Starts a flash plan, every sector written; over the module's
        unfinished flash it runs as that flash's recovery. With file= (a path)
        and sha256= (its SHA-256 in hex) it writes your file in place of the
        plan's images: the file holds the plan's ranges end to end, and core
        holds what it reads to that hash before anything is sent. Like a
        dump, it ends by clearing each module where it set a code, unless
        clear_caused=False (a plan whose own close clears still clears). A
        restore of your own (a copy you made, or a file of your own) is
        optional: own_restore=True journals that you hold one (none records
        no restore word), or a path names its raw file (the plan's images end
        to end); beside file= it is held to own_sha256=, or to the hash read
        at the call. same_car=True is your word that this is the car a
        journal begun with its VIN unread began on (a Recovery flagged
        ECUIO_RECOVERY_SAME_CAR, on any plan): the flash goes by the
        journal's ids; without it, only where the module answers every id
        the plan lists. folder none: the session's journal folder"""
        folder = self._folder(folder)
        flags = (_flags(parked, battery_support, may_unlock, may_clear, clear_caused) |
                 (e.ECUIO_OPERATION_SAME_CAR if same_car else 0))
        if own_restore:
            flags |= e.ECUIO_OPERATION_OWN_RESTORE
        own_file = None
        if isinstance(own_restore, (str, os.PathLike)):
            own_file = os.fspath(own_restore)
        if (file is None) != (sha256 is None):
            raise ValueError("file= and sha256= go together: the file and its SHA-256")
        if own_sha256 is not None and (own_file is None or file is None):
            raise ValueError("own_sha256= holds your restore file beside file=: a flash of "
                             "the plan's images takes that file by its path alone")
        if file is not None:
            if own_file is not None and own_sha256 is None:
                own_sha256 = _sha256_of(own_file)
            return self._file(plan, folder, file, sha256, flags, own_file, own_sha256)
        if own_file is not None:
            flags |= e.ECUIO_OPERATION_RAW_IMAGE
        q = self._request(plan, flags)
        _hold_end(self._handle())
        check(lib.ecuio_session_operation_start_from(self._handle(), ctypes.byref(q),
                                                     utf8(os.fspath(folder)), utf8(own_file)),
              "ecuio_session_operation_start_from")
        return self._write_started(q.operation)

    def _file(self, plan, folder, file, sha256, flags, own_file=None, own_sha256=None,
              candidate=None):
        q = self._request(plan, flags, candidate)
        _hold_end(self._handle())
        check(lib.ecuio_session_operation_flash_file(
            self._handle(), ctypes.byref(q), utf8(os.fspath(folder)),
            utf8(os.fspath(file)), utf8(sha256), utf8(own_file), utf8(own_sha256)),
            "ecuio_session_operation_flash_file")
        return self._write_started(q.operation)

    def _restore(self, plan, folder, image, raw, flags, sha256=None, candidate=None):
        if raw and sha256 is not None:
            return self._file(plan, folder, image, sha256, flags, candidate=candidate)
        if raw:
            flags |= e.ECUIO_OPERATION_RAW_IMAGE
        q = self._request(plan, flags, candidate)
        _hold_end(self._handle())
        check(lib.ecuio_session_operation_restore(
            self._handle(), ctypes.byref(q), utf8(os.fspath(folder)), utf8(os.fspath(image)),
            None),
            "ecuio_session_operation_restore")
        return self._write_started(q.operation)

    def restore(self, plan, folder=None, image=None, *, raw=False, sha256=None, parked=False,
                battery_support=False, may_unlock=False, may_clear=False,
                clear_caused=True):
        """Starts a restore of image (a copy's name in folder; with raw=True a
        file's path, which a car's bus takes only with sha256=, its SHA-256);
        every sector is written, then the codes cleared as flash() clears
        them. folder none: the session's journal folder"""
        folder = self._folder(folder)
        if image is None:
            raise ValueError("a restore names its image: a copy's name, or with raw=True "
                             "a file's path")
        return self._restore(plan, folder, image, raw,
                             _flags(parked, battery_support, may_unlock, may_clear,
                                    clear_caused), sha256)

    def recover(self, plan, folder=None, image=None, *, raw=False, sha256=None, parked=False,
                battery_support=False, may_unlock=False, may_clear=False,
                clear_caused=True, same_car=False, candidate=None):
        """Starts the recovery of a module whose flash didn't finish: with no
        image the flash's images again, else the copy (or with raw=True the
        file, with sha256= on a car's bus) its journal pinned. The car's own
        journal is the one recovered (named by its VIN), else one whose car's
        VIN wasn't read. A Recovery flagged ECUIO_RECOVERY_SAME_CAR, on any
        plan, goes by its journal's ids only with same_car=True, your word
        that this is the car the flash began on; else only where the
        bootloader answers an id the journal pins, with nothing erased or
        written otherwise. With no VIN answered, candidate= picks one of
        recovery_candidates(): it goes on a pinned id answered alike, or with
        same_car=True where the bootloader is silent or the journal pins no
        id; an answered id that differs stops it either way. One begun by
        another plugin or plan, or naming no sector, goes on by
        flash(same_car=True). While the car's VIN may still be read, a
        recovery with no candidate, like a flash over a journal of an
        unread VIN, raises Error with status TOO_SOON: start it again once
        identification is in. The codes are cleared as flash() clears
        them. folder none: the session's journal folder"""
        folder = self._folder(folder)
        flags = (_flags(parked, battery_support, may_unlock, may_clear, clear_caused) |
                 e.ECUIO_OPERATION_RECOVER |
                 (e.ECUIO_OPERATION_SAME_CAR if same_car else 0) |
                 (e.ECUIO_OPERATION_RECOVER_CANDIDATE if candidate is not None else 0))
        if image is not None:
            return self._restore(plan, folder, image, raw, flags, sha256, candidate)
        q = self._request(plan, flags, candidate)
        _hold_end(self._handle())
        check(lib.ecuio_session_operation_start_from(self._handle(), ctypes.byref(q),
                                                     utf8(os.fspath(folder)), None),
              "ecuio_session_operation_start_from")
        return self._write_started(q.operation)

    def recovery_candidates(self, channel):
        """The module's journals the car's VIN can't place, each a Candidate;
        [] once the VIN is read"""
        out = []
        while True:
            k = e.ecuio_recovery_candidate_t()
            k.struct_size = ctypes.sizeof(k)
            if lib.ecuio_session_get_recovery_candidate(self._handle(), channel, len(out),
                                                        ctypes.byref(k)) != 0:
                return out
            r = k.recovery
            out.append(Candidate(
                len(out), text(k.journal), text(k.vin), k.utc, k.pins, text(k.part),
                text(k.hardware), text(k.ecu_name), text(k.file),
                Recovery(self.modules[channel][0], _RECOVERY_STATES.get(r.state, str(r.state)),
                         r.flags, r.attempts,
                         None if r.operation == 0xFFFFFFFF else r.operation, r.sectors,
                         r.sectors_written, text(r.words), text(r.image))))

    def recoveries(self):
        """Each module's Recovery, in the modules' order. Until a journal
        folder is set (journal_folder(), or Session(journal_folder=)) no
        journal has been read, so none is known: a ValueError, not "none".
        Once core has started a write in this session (flash, restore or
        recover, each given its folder) core holds that run's own recovery,
        so it is returned even with no journal folder set; then only this
        session's own runs are known, not journals left by an earlier one:
        a module no accepted write ran on (the plan's rx_id) reads
        "unknown" in place of "none", while "needed" or "unreadable" is
        core's as it is. Where a write's module couldn't be read after its
        start, that write is not counted. A dump doesn't count. With a
        folder set each state is core's"""
        if self._journal is None and not self._wrote_to:
            raise ValueError("no journal folder is set, so no recovery is known: make the "
                             "session with journal_folder=, or call journal_folder() first")
        out = []
        for channel, (rx, _) in enumerate(self.modules):
            r = e.ecuio_module_recovery_t()
            r.struct_size = ctypes.sizeof(r)
            check(lib.ecuio_session_get_module_recovery(self._handle(), channel,
                                                        ctypes.byref(r)),
                  "ecuio_session_get_module_recovery")
            state = _RECOVERY_STATES.get(r.state, str(r.state))
            if state == "none" and self._journal is None and rx not in self._wrote_to:
                # trap: an earlier session's journal of this module was never read
                state = "unknown"
            out.append(Recovery(rx, state, r.flags,
                                r.attempts, None if r.operation == 0xFFFFFFFF else r.operation,
                                r.sectors, r.sectors_written, text(r.words), text(r.image)))
        return out
