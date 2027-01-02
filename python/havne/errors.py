# File/layer: python/havne/errors.py | Python 3.11+, the havne package
# Testing: PythonTest.test_session, test_version, test_export, test_expr
#
# What the package raises: core's refusals as Error, carrying the status's
# number, its name (ECUIO_ERR_BAD_URI is "BAD_URI") and core's detail text,
# a failed scrub check as CheckFailed (an Error naming the class), a
# refused expression as ExprRefused (an Error with its place), an unlock
# refused for time as TooSoon (an Error with the wait), and the two
# ways the library itself can fail to load.

from . import _ecuio

_NAMES = {getattr(_ecuio, n): n[len("ECUIO_ERR_"):]
          for n in dir(_ecuio) if n.startswith("ECUIO_ERR_")}
_NAMES[_ecuio.ECUIO_OK] = "OK"


def status_name(status):
    """A status's name, "BAD_URI" for ECUIO_ERR_BAD_URI; its number when
    the package doesn't know it (a newer core's)"""
    return _NAMES.get(status, str(status))


_REASON_OF = {_ecuio.ECUIO_ERR_CONSENT_REQUIRED: "no_consent"}


class Error(Exception):
    """A call core refused. status is core's ecuio_status_t, name its
    name, words core's text for it (ecuio_status_string) and detail what
    ecuio_last_error_detail said, "" when it said nothing. reason names
    the refusal, one of REASONS, where core's status alone says which:
    "no_consent" for CONSENT_REQUIRED. Core refuses parked, unlock and
    clear as INVALID_ARGUMENT and run_under_way and part_written as
    IN_USE, each shared with other refusals, so those read None: the
    detail's words are for the person, never matched here."""

    REASONS = ("parked", "unlock", "clear", "run_under_way", "part_written", "no_consent")

    def __init__(self, status, words, detail="", call=""):
        self.status = status
        self.name = status_name(status)
        self.words = words
        self.detail = detail
        self.call = call
        self.reason = _REASON_OF.get(status)
        text = f"{call}: {words} ({self.name})" if call else f"{words} ({self.name})"
        super().__init__(f"{text}: {detail}" if detail else text)


class CheckFailed(Error):
    """An export or report whose scrub check found a class of what it
    leaves out: nothing was written. failed_class is the class's word
    ("identification", "unattributable", "text_values", "activity" or
    "vin_shaped"; "unknown" for a class a newer core adds), never the
    value found."""

    def __init__(self, status, words, detail="", call="", failed_class="unknown"):
        super().__init__(status, words, detail, call)
        self.failed_class = failed_class


class ExprRefused(Error):
    """An expression core refuses as a computed signal's (check_expr,
    evaluate): at is the character it is refused at, counted from 1, and
    detail core's words, "the expression reads 'bost', which no signal
    is"."""

    def __init__(self, status, words, detail="", call="", at=0):
        super().__init__(status, words, detail, call)
        self.at = at


class TooSoon(Error):
    """An unlock refused for time, nothing sent: wait_ms is what is left of the
    level's delay, or 0 where the module's identity is still being read (ask
    again shortly)."""

    def __init__(self, status, words, detail="", call="", wait_ms=0):
        super().__init__(status, words, detail, call)
        self.wait_ms = wait_ms


_HOLDING_ENDS = ("recovery_needed", "check_failed")
_HOLDING_RECOVERIES = ("needed", "unreadable")


def recover_next(end, recovery=None):
    """True where the module may be part-written, so recover() comes next:
    the run's end holds (recovery_needed, check_failed), as havne-cli's
    end_holds, or core's recovery of the run's own module is needed or
    unreadable (a recover that ended canceled before its first erase
    leaves the module as it was); recovery None, not read, leaves the end
    alone to judge"""
    return end in _HOLDING_ENDS or recovery in _HOLDING_RECOVERIES


class RunEnded(Exception):
    """A run that ended short of saved, written or recovered
    (Operation.result): state its last OperationState, end its end's word,
    words core's for it, recovery core's recovery state of the run's own
    module read after the end (None where it couldn't be read), and
    recover_next True where the module may be part-written (recover_next():
    the end holds, or that recovery is needed or unreadable), so recover()
    is what comes next; the run itself has ended either way."""

    def __init__(self, state, recovery=None):
        self.state = state
        self.end = state.end
        self.words = state.words
        self.recovery = recovery
        self.recover_next = recover_next(state.end, recovery)
        said = f"the run ended {self.end}"
        said += f": {self.words}" if self.words else ""
        super().__init__(said + ("; recover() is next" if self.recover_next else ""))


class LibraryNotFound(ImportError):
    """No core library where the package looks for one"""


class LibraryVersionError(ImportError):
    """A core library of another version than the package's"""
