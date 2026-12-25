import ctypes

from . import _ecuio as e
from ._core import check, lib, utf8
from .errors import Error

TEXT_KINDS = (e.ECUIO_VALUE_TEXT, e.ECUIO_VALUE_HEX)


class _Focus:
    def _signal_id(self, s, where):
        """A signal's id from its key, a name one signal has
        (ecuio_signal_set_find) or its id: text no signal has, or a name
        several have (core's words list their keys), is a KeyError; an id
        that isn't an int (a bool isn't) or is outside 0-65535 a
        ValueError"""
        if isinstance(s, str):
            sset = lib.ecuio_session_signal_set(self._handle())
            if not sset:
                raise KeyError(f"no signal named {s!r} in {where}")
            keys = self._set_keys(sset)
            index = ctypes.c_uint32()
            try:
                check(lib.ecuio_signal_set_find(sset, keys, len(keys), utf8(s),
                                                ctypes.byref(index)), "ecuio_signal_set_find")
            except Error as refused:
                if refused.name != "INVALID_ARGUMENT":
                    raise
                raise KeyError(f"{where}: {refused.detail}") from None
            return sset.contents.defs[index.value].id
        if isinstance(s, bool) or not isinstance(s, int):
            raise ValueError(f"a signal id is an int, not {s!r}")
        if not 0 <= s <= 0xFFFF:
            raise ValueError(f"a signal id is 0-65535, not {s}")
        return s

    def set_focus(self, signals, min_sweep_ms=0, default_pick=False, no_rows=False):
        """Asks only the requests that carry these signals, until called
        again (ADR-0056): ids, keys or names one signal has of
        the session's set, in any order; an empty list asks the whole set
        again. The picks run in the fast class, the rest wait, parked.
        Before or after start(); on mock:// and replay:// it changes
        nothing. Text no signal has, or a name several have, is a KeyError
        with core's words (they list the keys); an id that isn't an int (a bool isn't) or
        is outside 0-65535 a ValueError; an id the set lacks, or a focus
        that leaves a requesting session nothing to ask, core's
        INVALID_ARGUMENT. min_sweep_ms: at least this long from one
        sweep's start to the next's (ADR-0056), for a slow
        adapter or a busy ECU; 0, the default, is none. One that isn't
        an int (a bool isn't) or is below 0 is a ValueError; one past
        ECUIO_FOCUS_MIN_SWEEP_MAX_MS, or one with an empty list, core's
        INVALID_ARGUMENT. default_pick: the focus is a front end's default
        pick, not a log's (ECUIO_FOCUS_DEFAULT_PICK), so a recording's
        header says "pick" in place of "focus"; with an empty list it is
        core's INVALID_ARGUMENT (an empty pick sets no focus). no_rows: with
        an empty list, ask no row of the set until called again
        (ECUIO_FOCUS_NO_ROWS), as havne-cli's runs do before start; a plan's
        run sets it itself (dump(), flash(), restore(), recover())."""
        if (isinstance(min_sweep_ms, bool) or not isinstance(min_sweep_ms, int)
                or not 0 <= min_sweep_ms <= 0xFFFFFFFF):
            raise ValueError(f"min_sweep_ms is a whole number, not {min_sweep_ms!r}")
        ids = [self._signal_id(s, "the session's set") for s in signals]
        picks = (ctypes.c_uint16 * len(ids))(*ids) if ids else None
        flags = ((e.ECUIO_FOCUS_DEFAULT_PICK if default_pick else 0) |
                 (e.ECUIO_FOCUS_NO_ROWS if no_rows else 0))
        check(lib.ecuio_session_set_focus_with(self._handle(), picks, len(ids),
                                               min_sweep_ms, flags),
              "ecuio_session_set_focus_with")

    def ranked_signals(self, added=()):
        """The session's default pick as the app and havne-cli's --pick
        ranked make it (cli/default_pick.h): the set's ranked signals
        (plot_rank nonzero; a text or hex signal's rank isn't counted) and
        the ids, keys or names added, in the set's order, each once. Empty when
        the set ranks none (an empty pick sets no focus, and the whole set
        is asked) and on a session that asks nothing (the mock, a replay, a
        listening session), where neither front end sets a pick. Text the
        set lacks is a KeyError, as in set_focus. Pass a list that
        isn't empty to set_focus(..., default_pick=True)."""
        extra = {self._signal_id(s, "the session's set") for s in added}
        if not self.info.flags & e.ECUIO_SESSION_INFO_REQUESTS:
            return []
        sset = lib.ecuio_session_signal_set(self._handle())
        if not sset:
            return []
        defs = [sset.contents.defs[i] for i in range(sset.contents.count)]

        def ranked(d):
            return d.plot_rank != 0 and d.kind not in TEXT_KINDS
        if not any(ranked(d) for d in defs):
            return []
        return [d.id for d in defs if ranked(d) or d.id in extra]

    def _listed(self, getter, name):
        """The ids a count-and-buffer getter lists (capacity 0 asks the
        count; a list that grew between the two calls is read again)"""
        handle = self._handle()
        count = ctypes.c_uint32(0)
        check(getter(handle, None, 0, ctypes.byref(count)), name)
        while True:
            room = count.value
            ids = (ctypes.c_uint16 * max(room, 1))()
            check(getter(handle, ids, room, ctypes.byref(count)), name)
            if count.value <= room:
                return list(ids[:count.value])

    def unsupported_signals(self):
        """The ids, in the set's order, of the Service 01 signals their ECU
        says it doesn't support (ecuio_session_get_unsupported_signals):
        the PID's bitmap leaves it out, and a computed signal with such an
        input is listed with it. Empty until a bitmap has been answered
        and on a profile with no Service 01 signals. mock:// walks its demo
        car's bitmaps at create, so under profile=obd2 it lists the set's
        signals the car doesn't answer."""
        return self._listed(lib.ecuio_session_get_unsupported_signals,
                            "ecuio_session_get_unsupported_signals")

    def signal_label(self, signal):
        """A signal's display name in this session
        (ecuio_session_get_signal_label): the label its car's PID 13 or
        PID 1D answer settled for an O2 sensor signal ("O2 B1S1 Voltage"),
        else its static name. signal is an id, a key or a name one signal
        has; the static name stays the signal's identity, a label is for
        display. Re-read where the channel support's generation moves."""
        sid = self._signal_id(signal, "signal_label")
        buf = ctypes.create_string_buffer(32)
        length = ctypes.c_uint32()
        check(lib.ecuio_session_get_signal_label(self._handle(), sid, buf, len(buf),
                                                 ctypes.byref(length)),
              "ecuio_session_get_signal_label")
        return buf.raw[:length.value].decode("utf-8")

    def absent_signals(self):
        """The ids, in the set's order, of the signals the session's frames
        name but don't carry (ecuio_session_get_absent_signals): a field
        past the end of every reply for ECUIO_ABSENT_AFTER_FRAMES frames,
        as an ECU that answers PID 55 with bank 1's byte alone; a signal
        that arrives later leaves the list. Judged from the values decoded
        for a values stream, so with none open (values() before start())
        it is empty."""
        return self._listed(lib.ecuio_session_get_absent_signals,
                            "ecuio_session_get_absent_signals")

    def unasked_signals(self):
        """The ids, in the set's order, of the signals the focus leaves
        unasked (ecuio_session_get_unasked_signals): those whose request
        it parks, and a computed one with such an input. Empty with no
        focus and on a session that asks nothing (mock://, replay://, a
        listener); the worker judges each focus as it takes it, so a list
        read at once after set_focus may still be the last one's."""
        return self._listed(lib.ecuio_session_get_unasked_signals,
                            "ecuio_session_get_unasked_signals")
