#!/usr/bin/env python3
import datetime
import os
import sys
import tempfile

MAX_DAYS = 7
DEFAULT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "known-flakes.txt")


def problems(lines, today):
    out = []
    for n, raw in enumerate(lines, 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        name, _, stamp = line.rpartition(" ")
        try:
            expiry = datetime.date.fromisoformat(stamp)
        except ValueError:
            expiry = None
        if not name or expiry is None:
            out.append("line %d: '%s' is not '<test name> <YYYY-MM-DD expiry>'" % (n, line))
        elif expiry < today:
            out.append("%s: the flake waiver expired on %s; fix the test or remove the line"
                       % (name.strip(), stamp))
        elif (expiry - today).days > MAX_DAYS:
            out.append("%s: the waiver's expiry %s is more than %d days away"
                       % (name.strip(), stamp, MAX_DAYS))
    return out


def check(path, today, quiet=False):
    if not os.path.isfile(path):
        return 0
    with open(path, encoding="utf-8") as f:
        found = problems(f.read().splitlines(), today)
    for p in [] if quiet else found:
        print("::error file=scripts/known-flakes.txt::" + p)
    return 1 if found else 0


def selftest():
    day = datetime.date(2026, 12, 7)
    assert problems([], day) == []
    assert problems(["# note", "", "A.b 2026-12-07", "C.d/1 2026-12-14"], day) == []
    expired = problems(["A.b 2026-12-06"], day)
    assert len(expired) == 1 and "A.b" in expired[0] and "2026-12-06" in expired[0], expired
    assert len(problems(["A.b 2026-12-15"], day)) == 1, "past the 7-day limit"
    assert len(problems(["A.b", "A.b soon", "2026-12-08"], day)) == 3, "malformed"
    with tempfile.TemporaryDirectory() as work:
        path = os.path.join(work, "flakes.txt")
        with open(path, "w", encoding="utf-8") as f:
            f.write("A.b 2026-12-01\n")
        assert check(path, day, quiet=True) == 1
        assert check(os.path.join(work, "none.txt"), day) == 0
    print("flake_waivers selftest: ok")
    return 0


def main(argv):
    if argv[1:] == ["selftest"]:
        return selftest()
    if len(argv) in (2, 3) and argv[1] == "check":
        return check(argv[2] if len(argv) == 3 else DEFAULT, datetime.date.today())
    print("usage: flake_waivers.py check [file] | selftest", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
