#

import ctypes

from . import _ecuio as e
from ._core import check, lib
from .conditions import _CHECKS, Finding


def finding(c):
    """An ecuio_check_finding_t as a Finding"""
    return Finding(_CHECKS.get(c.kind, "unknown"), c.arbitration_id,
                   bool(c.flags & e.ECUIO_CHECK_FINDING_EXTENDED),
                   bool(c.flags & e.ECUIO_CHECK_FINDING_WHOLE_BUS),
                   bool(c.flags & e.ECUIO_CHECK_FINDING_OPEN), c.at_us,
                   c.length_us, c.count)


class _Checks:
    def set_checks(self, on=True, gap_us=None, rate_drop=None, settle_us=None):
        """Runs the frames check on the session's frames for checks(), with
        these thresholds (None: the check's default; rate_drop a multiple
        of an ID's median, more than 1); on=False stops it. A set attached
        with a check term runs it with its own "checks" meanwhile. Before
        or after start()."""
        options = None
        if on:
            options = e.ecuio_check_options_t()
            options.gap_us = int(gap_us or 0)
            options.rate_drop_x100 = int(round(rate_drop * 100)) if rate_drop else 0
            options.settle_us = int(settle_us or 0)
        check(lib.ecuio_session_set_checks(
            self._handle(), ctypes.byref(options) if options is not None else None),
            "ecuio_session_set_checks")

    def check_summary(self):
        """The frames check's summary as it stands: an ecuio_check_summary_t"""
        out = e.ecuio_check_summary_t()
        check(lib.ecuio_session_get_check_summary(self._handle(), ctypes.byref(out)),
              "ecuio_session_get_check_summary")
        return out
