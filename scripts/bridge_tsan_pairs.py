import argparse
import re
import sys

RACE = "WARNING: ThreadSanitizer: data race"
ACCESS = re.compile(r"^  (Previous )?([Aa]tomic )?([Rr]ead|[Ww]rite) of size ")


def pairs_of(text):
    pairs = []
    for line in text.splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            a, sep, b = line.partition(" | ")
            if not sep or not a.strip() or not b.strip():
                raise ValueError("a pair is two frames split by ' | ': %r" % line)
            pairs.append((a.strip(), b.strip(), line))
    return pairs


def top(frames):
    return next((f for f in frames if "libtsan.so" not in f and " /usr/include/c++/" not in f), "")


def reports_of(lines):
    reports, cur, stack = [], None, None
    for line in lines:
        line = line.rstrip("\r\n")
        if line.startswith(RACE):
            cur = {"accesses": [], "summary": ""}
            reports.append(cur)
            stack = None
        elif cur is None:
            continue
        elif line.startswith("SUMMARY: ThreadSanitizer:"):
            cur["summary"] = line
            cur = None
        elif ACCESS.match(line):
            stack = []
            cur["accesses"].append(stack)
        elif line.startswith("    #") and stack is not None:
            stack.append(line)
        elif not line.strip() or not line.startswith("    "):
            stack = None
    return reports


def waiver(report, pairs):
    tops = [top(s) for s in report["accesses"]]
    if len(tops) != 2:
        return None
    for a, b, line in pairs:
        if (a in tops[0] and b in tops[1]) or (b in tops[0] and a in tops[1]):
            return line
    return None


def judge(lines, pairs):
    races, waived = [], {}
    for r in reports_of(lines):
        line = waiver(r, pairs)
        if line is None:
            races.append(r["summary"] or "SUMMARY: ThreadSanitizer: data race (a report with no SUMMARY line)")
        else:
            waived[line] = waived.get(line, 0) + 1
    return races, waived


def report(lines, a, b, under_b="app()", made_at="QUrl::~QUrl()"):
    head = ["  Write of size 8 at 0x1 by thread T1:", "    #0 free tsan_interceptors_posix.cpp:735 (libtsan.so.2+0x1)",
            "    #1 %s <null> (libQt6Core.so.6+0x2)" % a, "    #2 app() app/a.cpp:1 (test_bridge+0x3)", "",
            "  Previous atomic write of size 4 at 0x1 by main thread:",
            "    #0 fetch_sub /usr/include/c++/15/bits/atomic_base.h:641 (test_bridge+0x4)",
            "    #1 %s qatomic.h:1 (test_bridge+0x5)" % b, "    #2 %s app/b.cpp:2 (test_bridge+0x6)" % under_b, "",
            "  Location is heap block of size 96 at 0x1 allocated by main thread:",
            "    #0 malloc tsan_interceptors_posix.cpp:670 (libtsan.so.2+0x9)", "    #1 app() app/c.cpp:3 (test_bridge+0xa)", "",
            "  Thread T1 'Thread (pooled)' created by main thread at:", "    #0 pthread_create x (libtsan.so.2+0x7)",
            "    #1 %s <null> (libQt6Core.so.6+0x8)" % made_at, ""]
    return lines + [RACE + " (pid=1)"] + head + ["SUMMARY: ThreadSanitizer: data race in %s" % a]


def selftest():
    pairs = pairs_of("# why\nQUrl::~QUrl | QAtomicOps<int>::deref\n")
    deref = "QAtomicOps<int>::deref"
    cases = [
        ("the pair's two accesses", report([], "QUrl::~QUrl()", deref), 0, 1),
        ("the pair the other way round", report([], deref, "QUrl::~QUrl()"), 0, 1),
        ("one frame of the pair alone", report([], "QUrl::~QUrl()", "Bridge::read"), 1, 0),
        ("a pair frame below the other access's top", report([], "QUrl::~QUrl()", "Bridge::read", deref), 1, 0),
        ("the pair only in a thread's creation", report([], "Bridge::write", "Bridge::read", made_at=deref), 1, 0),
        ("two reports", report(report([], "QUrl::~QUrl()", deref), "a", "b"), 1, 1),
    ]
    bad = 0
    for name, lines, want_races, want_waived in cases:
        races, waived = judge(lines, pairs)
        if (len(races), sum(waived.values())) != (want_races, want_waived):
            bad += 1
            print("selftest: %s: %d races, %d waived" % (name, len(races), sum(waived.values())))
    try:
        pairs_of("QUrl::~QUrl\n")
        bad += 1
        print("selftest: a line with one frame was taken")
    except ValueError:
        pass
    print("selftest: %d of %d failed" % (bad, len(cases) + 1))
    return 1 if bad else 0


def main(argv):
    p = argparse.ArgumentParser(
        description="Sort a log of ThreadSanitizer data races by a list of frame pairs: a race is "
                    "waived when the top frame of one access (past the sanitizer's and libstdc++'s "
                    "own) holds one frame of a pair and the other access's the other.")
    sub = p.add_subparsers(dest="command", required=True)
    for name, what in (("races", "each race no pair waives, its SUMMARY line"),
                       ("waived", "how many races each pair waived")):
        c = sub.add_parser(name, help=what)
        c.add_argument("pairs")
        c.add_argument("log")
    sub.add_parser("selftest")
    args = p.parse_args(argv)
    if args.command == "selftest":
        return selftest()
    with open(args.pairs, encoding="utf-8") as f:
        pairs = pairs_of(f.read())
    with open(args.log, encoding="utf-8", errors="replace") as f:
        races, waived = judge(f, pairs)
    out = races if args.command == "races" else [
        "%d %s" % (n, line) for line, n in sorted(waived.items(), key=lambda x: -x[1])]
    for line in out:
        print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
