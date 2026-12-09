#!/usr/bin/env python3
import datetime
import os
import sys
import tempfile

MAX_DAYS = 7
DEFAULT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "known-flakes.txt")


def parse(raw):
    parts = raw.split(None, 3)
    if len(parts) < 4:
        return None
    try:
        return parts[0], datetime.date.fromisoformat(parts[1]), datetime.date.fromisoformat(parts[2])
    except ValueError:
        return None


def entries(lines):
    for n, raw in enumerate(lines, 1):
        line = raw.strip()
        if line and not line.startswith("#"):
            yield n, line, parse(line)


def problems(lines, today):
    out = []
    for n, line, row in entries(lines):
        if row is None:
            out.append("line %d: '%s' is not '<test> <added YYYY-MM-DD> <expiry YYYY-MM-DD> <root-cause note>'" % (n, line))
            continue
        name, added, expiry = row
        if expiry < today:
            out.append("%s: the flake waiver expired on %s; fix the test or remove the line" % (name, expiry))
        elif (expiry - added).days > MAX_DAYS or expiry < added:
            out.append("%s: the waiver runs %s to %s, not within %d days of its added date" % (name, added, expiry, MAX_DAYS))
    return out


def exclude(lines):
    names = [row[0] for _, _, row in entries(lines) if row]
    return "^(%s)$" % "|".join(names) if names else ""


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
    ok = ["A.b 2026-12-01 2026-12-07 timing race", "C.d/1 2026-12-07 2026-12-14 port reuse"]
    assert problems([], day) == []
    assert problems(["# note", ""] + ok, day) == []
    expired = problems(["A.b 2026-12-01 2026-12-06 race"], day)
    assert len(expired) == 1 and "expired" in expired[0], expired
    assert len(problems(["A.b 2026-12-07 2026-12-15 race"], day)) == 1, "past the 7-day limit"
    assert len(problems(["A.b 2026-12-07 2026-12-06 race"], day)) == 1, "expiry before added"
    assert len(problems(["A.b", "A.b 2026-12-07 2026-12-08", "A.b soon 2026-12-08 race"], day)) == 3, "malformed"
    assert exclude(ok) == "^(A.b|C.d/1)$" and exclude([]) == ""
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
    if len(argv) in (2, 3) and argv[1] == "exclude":
        path = argv[2] if len(argv) == 3 else DEFAULT
        with open(path, encoding="utf-8") as f:
            print(exclude(f.read().splitlines()))
        return 0
    if len(argv) in (2, 3) and argv[1] == "check":
        return check(argv[2] if len(argv) == 3 else DEFAULT, datetime.date.today())
    print("usage: flake_waivers.py check [file] | exclude [file] | selftest", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
