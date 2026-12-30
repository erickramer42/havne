import ctypes
import os
import re
import sys
import time
from pathlib import Path

import pytest

import havne

from conftest import skip_or_fail, until
from test_operation import FLASH, SLOW, WORDS, asking, erase_out, fake, kit  # noqa: F401

WINDOWS = sys.platform == "win32"
windows_only = pytest.mark.skipif(not WINDOWS, reason="Windows' session end alone")
WM_QUERYENDSESSION = 0x0011
WM_ENDSESSION = 0x0016
ENDSESSION_CRITICAL = 0x40000000

if WINDOWS:
    from ctypes import wintypes

    user32 = ctypes.WinDLL("user32", use_last_error=True)
    EACH = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user32.EnumWindows.argtypes = [EACH, wintypes.LPARAM]
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND,
                                                ctypes.POINTER(wintypes.DWORD)]
    user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    user32.SendMessageTimeoutW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM,
                                           wintypes.LPARAM, wintypes.UINT, wintypes.UINT,
                                           ctypes.POINTER(ctypes.c_size_t)]
    user32.ShutdownBlockReasonQuery.argtypes = [wintypes.HWND, wintypes.LPWSTR,
                                                ctypes.POINTER(wintypes.DWORD)]


def hold_windows():
    found = []

    @EACH
    def each(hwnd, _):
        name = ctypes.create_unicode_buffer(64)
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if (owner.value == os.getpid() and user32.GetClassNameW(hwnd, name, 64)
                and name.value == "EcuioEndHold"):
            found.append(hwnd)
        return True

    user32.EnumWindows(each, 0)
    return found


def ask(hwnd, how=0):
    answer = ctypes.c_size_t(99)
    assert user32.SendMessageTimeoutW(hwnd, WM_QUERYENDSESSION, 0, how, 0, 5000,
                                      ctypes.byref(answer))
    return answer.value


def reason_of(hwnd):
    words = ctypes.create_unicode_buffer(300)
    n = wintypes.DWORD(300)
    return words.value if user32.ShutdownBlockReasonQuery(hwnd, words,
                                                          ctypes.byref(n)) else None


def flags_of(s):
    from havne._core import lib

    flags = ctypes.c_uint32(0xFFFFFFFF)
    assert lib.ecuio_session_get_end_hold(s._handle(), ctypes.byref(flags)) == 0
    return flags.value


def refusing(s):
    return bool(flags_of(s) & havne.c.ECUIO_END_HOLD_REFUSING)


def dropped(s):
    end = time.monotonic() + 1
    while refusing(s) and time.monotonic() < end:
        time.sleep(0.01)
    return not refusing(s)


def words():
    from havne import _operation

    return _operation._END_HOLD_WORDS


STARTS = [
    ("flash", lambda r: r.flash(0, "folder", **WORDS), "ecuio_session_operation_start_from"),
    ("your file", lambda r: r.flash(0, "folder", file="image.bin", sha256="00" * 32, **WORDS),
     "ecuio_session_operation_flash_file"),
    ("restore", lambda r: r.restore(0, "folder", "copy", **WORDS),
     "ecuio_session_operation_restore"),
    ("recover", lambda r: r.recover(0, "folder", **WORDS),
     "ecuio_session_operation_start_from"),
]


@pytest.mark.parametrize("what, start, call", STARTS, ids=[s[0] for s in STARTS])
def test_each_write_start_arms_the_hold_first_and_goes_on_where_core_has_none(
        monkeypatch, what, start, call):
    from havne import _ecuio as e, _operation

    calls = []

    class Core:
        def ecuio_session_hold_end(self, handle, title, held):
            calls.append(("ecuio_session_hold_end", title, held))
            return e.ECUIO_ERR_NOT_IMPLEMENTED

        def __getattr__(self, name):
            def started(*args):
                calls.append((name,))
                return e.ECUIO_OK
            return started

    class Owner(_operation._Run):
        _plugin = None

        def _handle(self):
            return None

    monkeypatch.setattr(_operation, "lib", Core())
    start(Owner())
    assert calls == [("ecuio_session_hold_end", b"Havne", words().encode()), (call,)]


def test_the_words_are_havne_clis():
    header = Path(__file__).resolve().parents[2] / "cli" / "operation" / "operation_words.h"
    if not header.is_file():
        skip_or_fail("no cli/operation/operation_words.h beside the tests")
    found = re.search(r"kEndHoldWords\[\]\s*=((?:\s*\"[^\"]*\")+);",
                      header.read_text(encoding="utf-8"))
    assert found, "operation_words.h has no kEndHoldWords"
    assert "".join(re.findall(r"\"([^\"]*)\"", found.group(1))) == words()


@windows_only
def test_a_query_before_the_first_erase_stops_the_run_with_nothing_erased(kit):
    with fake(kit, **SLOW) as s:
        assert hold_windows() == [] and flags_of(s) == 0
        run = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
        (hwnd,) = hold_windows()
        until("the flash is unlocking", lambda: run.state().phase == "unlocking")
        assert ask(hwnd) == 1
        assert flags_of(s) == (havne.c.ECUIO_END_HOLD_ARMED | havne.c.ECUIO_END_HOLD_ASKED
                               | havne.c.ECUIO_END_HOLD_PENDING)
        done = run.wait(60)
        assert (done.end, done.sectors_done) == ("canceled", 0), done.words
        assert [r.state for r in s.recoveries()] == ["none"]
        assert ask(hwnd) == 1
    assert hold_windows() == []


@windows_only
def test_a_write_after_an_allowed_query_starts_only_once_the_end_is_called_off(kit):
    from havne import _operation

    with fake(kit) as s:
        _operation._hold_end(s._handle())
        (hwnd,) = hold_windows()
        assert ask(hwnd) == 1
        assert flags_of(s) & havne.c.ECUIO_END_HOLD_PENDING
        with pytest.raises(havne.Error) as refused:
            s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
        assert refused.value.name == "IN_USE", refused.value.detail
        assert "Windows is ending the session" in refused.value.detail
        assert [r.state for r in s.recoveries()] == ["none"]
        answer = ctypes.c_size_t(0)
        assert user32.SendMessageTimeoutW(hwnd, WM_ENDSESSION, 0, 0, 0, 5000,
                                          ctypes.byref(answer))
        assert not flags_of(s) & havne.c.ECUIO_END_HOLD_PENDING
        done = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS).wait(60)
        assert (done.end, done.sectors_done) == ("written", 2), done.words


@windows_only
def test_a_query_past_the_first_erase_is_refused_until_the_run_has_ended(kit):
    with fake(kit, **SLOW) as s:
        run = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
        (hwnd,) = hold_windows()
        until("the first erase is out, unanswered", lambda: erase_out(run.state()))
        assert ask(hwnd) == 0
        assert ask(hwnd, ENDSESSION_CRITICAL) == 0
        assert refusing(s) and reason_of(hwnd) == words()
        done = run.wait(60)
        assert (done.end, done.sectors_done) == ("written", 2), done.words
        assert dropped(s) and reason_of(hwnd) is None
        assert ask(hwnd) == 1
    assert hold_windows() == []


@windows_only
def test_a_query_at_the_ignition_off_question_is_allowed_and_stops_it(kit):
    with asking(kit) as (s, run):
        (hwnd,) = hold_windows()
        until("the ignition-off question", lambda: run.state().phase == "ignition_off")
        assert dropped(s) and reason_of(hwnd) is None
        assert ask(hwnd) == 1
        done = run.wait(60)
        assert (done.end, done.sectors_done) == ("written", 2), done.words


@windows_only
def test_a_run_failed_past_its_erase_drops_the_hold_with_the_session_open(kit):
    with fake(kit, "silent", **SLOW) as s:
        run = s.flash(FLASH, kit["folder"], own_restore=True, **WORDS)
        (hwnd,) = hold_windows()
        until("the first erase is out, unanswered", lambda: erase_out(run.state()))
        assert ask(hwnd) == 0
        assert refusing(s)
        stopped = run.wait(60)
        assert stopped.end == "recovery_needed", stopped.words
        assert dropped(s) and reason_of(hwnd) is None
        assert ask(hwnd) == 1
