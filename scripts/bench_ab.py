# File/layer: scripts/bench_ab.py | Python 3.8+, no packages
# Testing: none (a measurement harness; its parsers checked against
#          bench_bridge's and bench_timing's output, 2026-11-01)
#
# Two builds' benchmarks, compared run by run. Back-to-back runs of one
# build vary by tens of percent on a desktop (40 % in the bisect behind
# ADR-0042's decode index), so one run of each proves nothing: this runs
# A, B, A, B ... and reports each figure's median, lowest and highest per
# build, and B's median over A's. A change that moves a figure by less
# than the spread of either build hasn't moved it.
#
#   python3 scripts/bench_ab.py [-n N] [--b-args ARGS] <tree A> <tree B> load
#   python3 scripts/bench_ab.py [-n N] [--b-args ARGS] <tree A> <tree B> timing [seconds]
#   python3 scripts/bench_ab.py [-n N] [--b-args ARGS] <tree A> <tree B> decode
#
# load: bench_bridge --load (the replay fixture through the bridge):
#   the worker's frames a second looping, and frame to GUI thread p99 at
#   100x. timing: bench_timing (each transport against the fakes, the
#   fake's 4 ms reply): each transport's lowest P50 latency and its
#   requests a second. decode: bench_bridge --decode, core's decode a
#   frame under obd2, eight computed signals and a chain of eight, with
#   and without a condition set, then its replay worker's frames a
#   second; a figure only B has (a set A's core refuses, a row A's
#   bench lacks) is listed with B's alone.
#   --b-args adds ARGS (split as a shell would) to B's command alone, so
#   one tree runs against itself with an option: `bench_ab.py -n 7 build
#   build load --b-args "--conditions largest"` is the bridge's load run
#   with the largest condition set attached (ADR-0063).
#   N is 5 by default. The trees are build trees with the bench targets
#   built (Release); each run's raw output and a CSV
#   of every figure go to bench-ab/<stamp>/ under $HAVNE_LOGS (default
#   the temp folder's havne-logs/).

import os
import re
import shlex
import shutil
import statistics
import subprocess
import sys
import tempfile
import time


def exe(tree, name):
    for sub in ("tests/Release", "tests"):
        for suffix in (".exe", ""):
            path = os.path.join(tree, sub, name + suffix)
            if os.path.isfile(path):
                return path
    sys.exit(f"bench_ab: no {name} in {tree}/tests (build its target first)")


def bench_env(command):
    env = dict(os.environ)
    env["HAVNE_TEST_SOURCE_DIR"] = os.path.dirname(
        os.path.dirname(os.path.abspath(__file__)))
    fake = os.path.join(os.path.dirname(command[0]), "fake_j2534.dll")
    if os.path.isfile(fake):
        env["FAKE_J2534_DLL_PATH"] = fake
    return env


def cells(line):
    return [c.strip() for c in line.strip().strip("|").split("|")]


def parse_load(text):
    """bench_bridge --load's table: the looping row's worker frames/s and
    the 100x row's frame-to-GUI p99"""
    out = {}
    for line in text.splitlines():
        if not line.startswith("| "):
            continue
        c = cells(line)
        if c[0].startswith("full speed, looping") and len(c) > 6:
            out["worker frames/s"] = float(c[2])
        elif c[0].startswith("100x") and len(c) > 6:
            out["100x frame to GUI p99, ms"] = float(c[6].split("/")[1])
    return out


def parse_decode(text):
    """bench_bridge --decode's tables: each row's median, named with its
    table's own column (ns a frame, frames a second)"""
    out = {}
    unit = "ns a frame"
    for line in text.splitlines():
        if not line.startswith("| "):
            continue
        c = cells(line)
        if len(c) >= 2 and re.match(r"^[0-9.]+$", c[1]):
            out[f"{c[0]}, {unit}"] = float(c[1])
        elif len(c) >= 2:
            unit = c[1]
    return out


def parse_timing(text, seconds):
    """bench_timing's table: per transport, the lowest P50 latency and the
    requests a second"""
    out = {}
    for line in text.splitlines():
        if not line.startswith("| ") or line.startswith("| Transport"):
            continue
        c = cells(line)
        if len(c) < 7 or not c[3].isdigit():
            continue
        name = c[0].split(" (")[0]
        m = re.match(r"([0-9.]+)", c[6])
        if m:
            out[f"{name} P50 latency, ms (lowest)"] = float(m.group(1))
        out[f"{name} requests/s"] = int(c[3]) / seconds
    return out


def new_out_dir():
    runs = os.path.join(os.environ.get("HAVNE_LOGS") or os.path.join(tempfile.gettempdir(), "havne-logs"),
                        "bench-ab")
    for old in os.listdir(runs) if os.path.isdir(runs) else []:
        if time.time() - os.path.getmtime(os.path.join(runs, old)) > 14 * 86400:
            shutil.rmtree(os.path.join(runs, old), ignore_errors=True)
    return os.path.join(runs, time.strftime("%Y%m%d-%H%M%S"))


def usage():
    for line in open(__file__, encoding="utf-8"):
        if not line.startswith("#"):
            break
        print(line[2:].rstrip())
    sys.exit(2)


def worse(name, ma, mb, pct):
    if not ma:
        return False
    lower_better = bool(re.search(r"(^|[ ,])ms\b|ns a frame", name))
    change = (mb - ma) / ma * 100 if lower_better else (ma - mb) / ma * 100
    return change > pct


def selftest():
    assert worse("p99, ms", 10, 10.6, 5) and not worse("p99, ms", 10, 10.4, 5)
    assert worse("x requests/s", 100, 94, 5) and not worse("x requests/s", 100, 96, 5)
    assert not worse("x requests/s", 100, 150, 5) and not worse("a, ns a frame", 10, 5, 5)
    print("bench_ab selftest: ok")


def main():
    if sys.argv[1:] == ["selftest"]:
        return selftest()
    n = 5
    fail_over = None
    b_args = []
    args = []
    given = sys.argv[1:]
    i = 0
    # The flags go before, between or after the trees and the kind
    while i < len(given):
        if given[i] in ("-n", "--b-args", "--fail-over"):
            if i + 1 >= len(given):
                usage()
            if given[i] == "-n":
                n = int(given[i + 1])
            elif given[i] == "--fail-over":
                fail_over = float(given[i + 1])
            else:
                b_args = shlex.split(given[i + 1])
            i += 2
        else:
            args.append(given[i])
            i += 1
    most = 4 if len(args) > 2 and args[2] == "timing" else 3
    if len(args) < 3 or len(args) > most or \
            args[2] not in ("load", "timing", "decode"):
        usage()
    trees, kind = args[:2], args[2]
    seconds = int(args[3]) if kind == "timing" and len(args) > 3 else 10
    if kind in ("load", "decode"):
        cmds = [[exe(t, "bench_bridge"), "--" + kind] for t in trees]
    else:
        cmds = [[exe(t, "bench_timing"), str(seconds)] for t in trees]
    cmds[1] += b_args
    out_dir = new_out_dir()
    os.makedirs(out_dir, exist_ok=True)
    figures = [{}, {}]
    for i in range(n):
        for side in (0, 1):
            run = subprocess.run(cmds[side], capture_output=True, text=True, errors="replace",
                                 env=bench_env(cmds[side]), stdin=subprocess.DEVNULL)
            text = run.stdout + run.stderr
            label = "AB"[side]
            with open(os.path.join(out_dir, f"{label}{i + 1}.txt"), "w", encoding="utf-8") as fh:
                fh.write(text)
            got = (parse_load(text) if kind == "load" else
                   parse_decode(text) if kind == "decode" else
                   parse_timing(text, seconds))
            if run.returncode != 0 or not got:
                sys.exit(f"bench_ab: run {label}{i + 1} failed (exit {run.returncode}); see {out_dir}")
            for k, v in got.items():
                figures[side].setdefault(k, []).append(v)
            print(f"run {i + 1}/{n} {label}: " + ", ".join(f"{k} {v:g}" for k, v in got.items()), flush=True)
    with open(os.path.join(out_dir, "figures.csv"), "w", encoding="utf-8") as fh:
        fh.write("build,figure,run,value\n")
        for side in (0, 1):
            for k, vs in figures[side].items():
                for j, v in enumerate(vs):
                    fh.write(f"{'AB'[side]},\"{k}\",{j + 1},{v}\n")
    b_named = f" {' '.join(b_args)}" if b_args else ""
    print(f"\nA = {trees[0]}\nB = {trees[1]}{b_named}\n{n} runs each, alternated; raw output in {out_dir}\n")
    print(f"| Figure | A median (lowest to highest) | B median (lowest to highest) | B / A |")
    print("|---|---|---|---|")
    regressed = []
    for k in figures[0]:
        a, b = figures[0][k], figures[1].get(k, [])
        if not b:
            continue
        ma, mb = statistics.median(a), statistics.median(b)
        ratio = f"{mb / ma:.2f}" if ma else "-"
        if fail_over is not None and worse(k, ma, mb, fail_over):
            regressed.append(k)
        print(f"| {k} | {ma:g} ({min(a):g} to {max(a):g}) | {mb:g} ({min(b):g} to {max(b):g}) | {ratio} |")
    for k, b in figures[1].items():
        if k not in figures[0]:
            mb = statistics.median(b)
            print(f"| {k} | - | {mb:g} ({min(b):g} to {max(b):g}) | - |")
    if regressed:
        sys.exit(f"bench_ab: B is worse than A by over {fail_over:g} %: " + "; ".join(regressed))


if __name__ == "__main__":
    main()
