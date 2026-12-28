import ctypes
import threading

import pytest

import havne
from havne import _conversation, _ecuio
from havne._core import lib
from havne import _recorder as recorder_module

BAD_URI = b"nonsense://nowhere"


def failed_create_detail():
    handle = ctypes.POINTER(_ecuio.ecuio_session_t)()
    assert lib.ecuio_session_create(BAD_URI, ctypes.byref(handle)) != _ecuio.ECUIO_OK
    return lib.ecuio_last_error_detail()


def test_a_failure_of_a_call_that_sets_no_detail_carries_no_older_calls_words():
    with havne.Session("mock://py") as s:
        assert failed_create_detail()
        out = ctypes.POINTER(_ecuio.ecuio_queue_t)()
        rc = lib.ecuio_queue_open(s._handle(), 99, 8, ctypes.byref(out))
        assert rc == _ecuio.ECUIO_ERR_INVALID_ARGUMENT
        with pytest.raises(havne.Error) as e:
            havne._core.check(rc, "ecuio_queue_open")
        assert e.value.detail == ""


def test_a_recorder_call_that_fails_carries_no_older_calls_words():
    assert failed_create_detail()
    rc = lib.ecuio_recorder_note(None, b"x")
    assert rc == _ecuio.ECUIO_ERR_NULL_ARGUMENT
    assert lib.ecuio_last_error_detail() == b""
    assert failed_create_detail()
    state = _ecuio.ecuio_recorder_state_t()
    assert lib.ecuio_recorder_get_state(None, ctypes.byref(state)) != _ecuio.ECUIO_OK
    assert lib.ecuio_last_error_detail() == b""


def test_the_unlock_states_are_the_attempts_and_none_of_the_flags():
    names = _conversation._UNLOCKS
    assert names == {0: "none", 1: "waiting", 2: "seed", 3: "key", 4: "unlocked",
                     5: "failed", 6: "ended", 7: "lost", 8: "no_level", 9: "key_too_long",
                     10: "busy", 11: "delayed", 12: "already_unlocked", 13: "refused"}
    values = [getattr(_ecuio, n) for n in dir(_ecuio)
              if n.startswith("ECUIO_UNLOCK_") and not n.startswith("ECUIO_UNLOCK_REFUSED_")
              and not n.startswith("ECUIO_UNLOCK_LINE_")]
    assert sorted(values) == sorted(names)


def test_a_pid_s_signal_id_is_the_headers_band():
    assert _ecuio.ECUIO_OBD2_PID_SIG_ID_BASE == 11000
    assert _ecuio.ECUIO_OBD2_PID_SIG_ID(0x0A, 0) == 11000 + 0x0A * 8
    assert _ecuio.ECUIO_OBD2_PID_SIG_ID(0x55, 1) == 11000 + 0x55 * 8 + 1


class FolderLib:
    """A recorder whose folder grows between the two calls"""

    def __init__(self, sizes):
        self.sizes = list(sizes)
        self.rooms = []

    def ecuio_recorder_get_folder(self, recorder, buf, room, out_len):
        size = self.sizes.pop(0) if len(self.sizes) > 1 else self.sizes[0]
        out_len._obj.value = size
        self.rooms.append(room)
        if buf is not None and room > 0:
            text = (b"f" * size)[:room - 1]
            ctypes.memmove(buf, text + b"\0", len(text) + 1)
        return _ecuio.ECUIO_OK


def test_a_folder_that_grows_between_the_two_calls_is_read_again(monkeypatch):
    fake = FolderLib([5, 12])
    monkeypatch.setattr(recorder_module, "lib", fake)
    r = object.__new__(recorder_module.Recorder)
    r._r, r._lock = None, threading.RLock()
    assert r.folder == "f" * 12
    assert fake.rooms == [0, 6, 13]


def test_a_queue_read_that_fails_carries_no_older_calls_words():
    with havne.Session("mock://py") as s:
        out = ctypes.POINTER(_ecuio.ecuio_queue_t)()
        assert lib.ecuio_queue_open(s._handle(), _ecuio.ECUIO_QUEUE_VALUES, 8,
                                    ctypes.byref(out)) == _ecuio.ECUIO_OK
        try:
            count = ctypes.c_uint32()
            dropped = ctypes.c_uint64()
            frames = (_ecuio.ecuio_frame_t * 1)()
            conds = (_ecuio.ecuio_condition_event_t * 1)()
            calls = (
                (lib.ecuio_queue_read_frames, frames, _ecuio.ECUIO_ERR_INVALID_ARGUMENT),
                (lib.ecuio_queue_read_conditions, conds, _ecuio.ECUIO_ERR_INVALID_ARGUMENT),
                (lib.ecuio_queue_read_values, None, _ecuio.ECUIO_ERR_NULL_ARGUMENT),
            )
            for read, buf, want in calls:
                assert failed_create_detail()
                rc = read(out, buf, 1, ctypes.byref(count), ctypes.byref(dropped), 0)
                assert rc == want
                assert lib.ecuio_last_error_detail() == b""
        finally:
            lib.ecuio_queue_close(out)


def test_closing_a_recorder_carries_no_older_calls_words():
    assert failed_create_detail()
    lib.ecuio_recorder_close(None, None)
    assert lib.ecuio_last_error_detail() == b""


def test_a_recorder_attach_or_signal_file_that_fails_carries_no_older_calls_words():
    for call in (lambda: lib.ecuio_recorder_signal_file(None, None),
                 lambda: lib.ecuio_session_record(None, None)):
        assert failed_create_detail()
        assert call() == _ecuio.ECUIO_ERR_NULL_ARGUMENT
        assert lib.ecuio_last_error_detail() == b""
