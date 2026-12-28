import ctypes
import threading
import time
from collections import namedtuple

from . import _ecuio as e
from ._core import check, lib, text, utf8

RecorderState = namedtuple("RecorderState", "state frame_rows value_rows records_dropped "
                                            "notes_dropped reason conditions_lost windows "
                                            "preroll_short frames_passed",
                           defaults=(0, 0, 0))
RecorderState.__doc__ = ("A recorder's state: \"active\", \"armed\" (an armed recorder between "
                         "windows), \"detached\" (its session destroyed; notes go on) or "
                         "\"failed\"; the rows written to frames.csv and signals.csv; records "
                         "the full ring dropped and notes the full queue dropped; the OS's "
                         "reason for a failed write, else None; the condition events the ring "
                         "and its carry had no room for, which a drop line in events.log names "
                         "too; and an armed recorder's windows opened, those of them whose "
                         "pre-roll a full ring cut, and the frames it let go outside every "
                         "window (0 for any other recorder)")

_RECORDER_STATES = {e.ECUIO_RECORDING_ACTIVE: "active",
                    e.ECUIO_RECORDING_ARMED: "armed",
                    e.ECUIO_RECORDING_DETACHED: "detached",
                    e.ECUIO_RECORDING_FAILED: "failed"}


class Recorder:
    """A recording of a session (ADR-0049), opened before or after its
    start (ADR-0056) and counting from then; core's recorder outlives its
    session's destroy, but Session.close() closes the recorders it opened,
    so notes and marks go on until the session's close or close(), the
    first; state() says what it wrote and lost.

    armed=True (ADR-0063) writes nothing until a condition of the
    session's set with record turns ON, then a folder per window, from its
    before ahead of the firing to its after past the last record condition
    turning OFF or stale; folder is the newest window's, "" before the
    first. The session needs a set with an enabled condition that records,
    or Error (ECUIO_ERR_INVALID_ARGUMENT, "no condition records")."""

    def __init__(self, session, root, label=None, armed=False):
        handle = session._handle()
        self._closed_state = None
        # trap: reentrant, as the session's finalizer may close it on a thread holding it
        self._lock = threading.RLock()
        opts = e.ecuio_record_options_t()
        opts.root_utf8 = utf8(str(root))
        opts.label_utf8 = utf8(label) if label else None
        opts.flags = e.ECUIO_RECORD_ARMED if armed else 0
        self._r = ctypes.POINTER(e.ecuio_recorder_t)()
        check(lib.ecuio_recorder_open(ctypes.byref(opts), ctypes.byref(self._r)),
              "ecuio_recorder_open")
        try:
            file = session._decoding_file()
            if file:
                check(lib.ecuio_recorder_signal_file(self._r, file),
                      "ecuio_recorder_signal_file")
            check(lib.ecuio_session_record(handle, self._r), "ecuio_session_record")
        except Exception:
            lib.ecuio_recorder_close(self._r, None)
            self._r = None
            raise

    @property
    def folder(self):
        n = ctypes.c_uint32()
        with self._lock:
            lib.ecuio_recorder_get_folder(self._r, None, 0, ctypes.byref(n))
            while True:
                room = n.value + 1
                buf = ctypes.create_string_buffer(room)
                check(lib.ecuio_recorder_get_folder(self._r, buf, room, ctypes.byref(n)),
                      "ecuio_recorder_get_folder")
                if n.value < room:
                    break
        return text(buf.raw)

    def note(self, line):
        with self._lock:
            check(lib.ecuio_recorder_note(self._r, utf8(line)), "ecuio_recorder_note")

    def mark(self, label):
        with self._lock:
            check(lib.ecuio_recorder_mark(self._r, utf8(label)), "ecuio_recorder_mark")

    @staticmethod
    def _read_state(r):
        s = e.ecuio_recorder_state_t()
        check(lib.ecuio_recorder_get_state(r, ctypes.byref(s)), "ecuio_recorder_get_state")
        return RecorderState(_RECORDER_STATES.get(s.state, "unknown"), s.frame_rows,
                             s.value_rows, s.records_dropped, s.notes_dropped,
                             text(s.reason) if s.state == e.ECUIO_RECORDING_FAILED else None,
                             s.conditions_lost, s.windows, s.preroll_short, s.frames_passed)

    @staticmethod
    def _settled_state(r):
        """The state, once a detached session's last records are taken
        (ECUIO_RECORDER_DRAINED; an armed recorder's windows wait on its
        writer), 2 s at most: past that, the state as it stands, whose
        rows and windows may still grow. close() waits here holding the
        recorder's lock, so a state() on another thread waits too."""
        give_up = time.monotonic() + 2.0
        while True:
            s = e.ecuio_recorder_state_t()
            check(lib.ecuio_recorder_get_state(r, ctypes.byref(s)), "ecuio_recorder_get_state")
            if (s.state != e.ECUIO_RECORDING_DETACHED or s.flags & e.ECUIO_RECORDER_DRAINED
                    or time.monotonic() >= give_up):
                return Recorder._read_state(r)
            time.sleep(0.01)

    def state(self):
        """Its RecorderState now; after close(), the one the close read
        first. The rows are what the writer had written then (the close
        writes the rest); the drops and conditions_lost are counted as
        records go in, so they are final once the session was destroyed
        before the close, as Session.close() does"""
        with self._lock:
            if self._r is None:
                return self._closed_state
            return self._read_state(self._r)

    def close(self, why=None):
        """Closes the recording (its files end whole, with the summary)
        and returns the state read just before, once a destroyed session's
        last records are taken (2 s at most, else the state then, not
        final); None when it was closed already. A write that failed raises Error after the close; so does
        a state that couldn't be read, the recording closed all the same."""
        with self._lock:
            if self._r is None:
                return None
            r, self._r = self._r, None
            try:
                self._closed_state = self._settled_state(r)
            finally:
                check(lib.ecuio_recorder_close(r, utf8(why) if why else None),
                      "ecuio_recorder_close")
            return self._closed_state
