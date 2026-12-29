"""Session.request (ADR-0086): a research tool's raw request to one of the
session's modules, through core's ISO-TP, timing and read-only ceiling."""

import ctypes
import time
from collections import namedtuple

from . import _ecuio as e
from ._core import check, lib

Answer = namedtuple("Answer", "state nrc pending_count p2_ms p2star_ms elapsed_us reply flags")
Answer.__doc__ = """A raw request's answer: state one of "answered", "refused",
"unanswered", "not-allowed", "denied", "unsent", "busy" and "too-long"; nrc
a refusal's code; pending_count the 7F xx 78 replies before the end; p2_ms
and p2star_ms the pair's after it; elapsed_us from the write to the end;
reply the reply's bytes; flags core's ECUIO_RAW_ANSWER_*"""

_STATES = {
    e.ECUIO_RAW_ANSWERED: "answered",
    e.ECUIO_RAW_REFUSED: "refused",
    e.ECUIO_RAW_UNANSWERED: "unanswered",
    e.ECUIO_RAW_NOT_ALLOWED: "not-allowed",
    e.ECUIO_RAW_DENIED: "denied",
    e.ECUIO_RAW_UNSENT: "unsent",
    e.ECUIO_RAW_BUSY: "busy",
    e.ECUIO_RAW_TOO_LONG: "too-long",
}

_WAIT_MOST_S = e.ECUIO_RAW_TIMEOUT_MOST_MS / 1000 + 30


class _Raw:
    def request(self, tx, rx, payload, timeout=None):
        """Sends payload (bytes) to the module on the pair tx, rx (29-bit when
        either is past 0x7FF) and waits for its answer: an Answer. timeout:
        seconds for the first reply, None for the pair's P2. Outside the
        read-only ceiling (10 01, 10 03, 3E 00, 3E 80, 19's reports, 22,
        24) the answer is "not-allowed" and nothing is sent. A pair that is
        none of the session's modules is core's INVALID_ARGUMENT."""
        for name, can_id in (("tx", tx), ("rx", rx)):
            if not 0 <= can_id <= 0x1FFFFFFF:
                raise ValueError("%s %d is no CAN ID: 0 to 0x1FFFFFFF" % (name, can_id))
        payload = bytes(payload)
        if not 1 <= len(payload) <= e.ECUIO_RAW_REQUEST_MAX:
            raise ValueError("a request carries 1 to %d bytes, not %d"
                             % (e.ECUIO_RAW_REQUEST_MAX, len(payload)))
        q = e.ecuio_raw_request_t()
        q.tx_id = tx
        q.rx_id = rx
        q.flags = e.ECUIO_RAW_REQUEST_EXTENDED if max(tx, rx) > 0x7FF else 0
        q.timeout_ms = 0 if timeout is None else max(1, int(round(timeout * 1000)))
        q.length = len(payload)
        ctypes.memmove(q.payload, payload, len(payload))
        request_id = ctypes.c_uint32()
        check(lib.ecuio_session_request(self._handle(), ctypes.byref(q),
                                        ctypes.byref(request_id)), "ecuio_session_request")
        out = e.ecuio_raw_answer_t()
        deadline = time.monotonic() + _WAIT_MOST_S
        while True:
            check(lib.ecuio_session_get_raw_answer(self._handle(), request_id.value,
                                                   ctypes.byref(out)),
                  "ecuio_session_get_raw_answer")
            if out.state != e.ECUIO_RAW_WAITING:
                break
            if time.monotonic() >= deadline:
                raise TimeoutError("raw request %d had no end in %d s"
                                   % (request_id.value, _WAIT_MOST_S))
            time.sleep(0.005)
        return Answer(_STATES.get(out.state, str(out.state)), out.nrc, out.pending_count,
                      out.p2_ms, out.p2star_ms, out.elapsed_us,
                      bytes(out.reply[:out.reply_length]), out.flags)
