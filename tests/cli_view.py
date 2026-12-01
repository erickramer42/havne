# File/layer: tests/cli_view.py | test-only, Python 3.8+, no packages
# Testing: HARNESS (ctest CliViewRunTest.*): havne-cli view (ADR-0049
#          section 5) from outside the process, on the two pulls in
#          tests/fixtures/recording/
#
#   python tests/cli_view.py once <havne-cli> <pull-early> <pull-late>
#   python tests/cli_view.py deltas <havne-cli> <pull-twice> <pull-early>
#   python tests/cli_view.py shifted <havne-cli> <pull-twice> <pull-early>
#   python tests/cli_view.py instant <havne-cli> <pull-twice> <pull-early>
#   python tests/cli_view.py past <havne-cli> <pull-twice> <pull-early>
#   python tests/cli_view.py interrupt <havne-cli> <pull-twice> <pull-early>
#
# once: over many zooms and alignments, a signal's columns count each of
# its samples once when the axis covers the recording (the default axis
# does): none lost where the axis starts before a recording, none counted
# twice where its first column is split. deltas: a
# delta is taken only between a signal of one name in one unit (a copy of
# the first recording with its speed relabeled mph has none for it), and
# never from a recording's own line when a signal is named twice.
# shifted: a copy of the first recording with every sample half a second
# later, aligned on the same pull, differs from it in no column at any
# zoom. instant: a span that ends on a recording's first microsecond
# holds its sample there. past: a pull number past a recording's pulls
# leaves that recording off the axis while the other is drawn.
# interrupt: a view held at its first search's ask
# (the stretches, a pull to align on, a level's rise) and interrupted ends
# with the interrupted end line and exit 1, and writes nothing the search
# would have given; and the same at the first ask of a search's second
# call, the stretches its count asked for.

import csv
import json
import math
import os
import signal
import subprocess
import sys
import tempfile
import threading
import time

SIGNALS = ["--signal", "RPM", "--signal", "Throttle", "--signal", "Coolant",
           "--signal", "VIN"]


def view(cli, folders, args):
    done = subprocess.run([cli, "view"] + folders + args, capture_output=True)
    if done.returncode != 0:
        raise SystemExit(f"FAIL  view {' '.join(args)} exited "
                         f"{done.returncode}: {done.stderr.decode()}")
    return [json.loads(l) for l in done.stdout.decode("utf-8").splitlines()]


def once(cli, folders):
    alignments = [[], ["--align-on", "rise:RPM:4000"],
                  ["--align-on", "fall:RPM:3000", "--hysteresis", "100"],
                  ["--align-on", "marker:pull"], ["--align-on", "utc"]]
    zooms = ["1", "3", "7", "13", "40", "77", "400", "1000", "9999"]
    bad = 0
    for align in alignments:
        for n in zooms:
            args = align + ["--columns", n] + SIGNALS
            rows = view(cli, folders, args)
            samples = {(r["recording"], r["name"]): r["samples"]
                       for r in rows if r["type"] == "signal"}
            for r in rows:
                if r["type"] != "columns":
                    continue
                key = (r["recording"], r["signal"])
                if sum(r["samples"]) != samples[key]:
                    print(f"FAIL  {' '.join(args)}: recording {key[0]}'s "
                          f"{key[1]} counts {sum(r['samples'])} of "
                          f"{samples[key]} samples")
                    bad += 1
    if bad == 0:
        print(f"ok    {len(alignments) * len(zooms)} views count every "
              f"sample once")
    return 1 if bad else 0


def samples_of(folder):
    """Each number signal's (host_us, value) in signals.csv's order"""
    out = {}
    with open(os.path.join(folder, "signals.csv"), encoding="utf-8-sig",
              newline="") as f:
        for row in csv.DictReader(f):
            try:
                value = float(row["value"])
            except ValueError:
                continue
            out.setdefault(row["signal"], []).append(
                (int(row["host_us"]), value))
    return out


def by_hand(points, t0, t1):
    """What a stats line owes over [t0, t1]"""
    inside = [(t, v) for t, v in points if t0 <= t <= t1]
    before = [v for t, v in points if t <= t0]
    upto = [v for t, v in points if t <= t1]
    want = {"samples": len(inside),
            "first": before[-1] if before else None,
            "last": upto[-1] if upto else None}
    if inside:
        low = min(v for _, v in inside)
        high = max(v for _, v in inside)
        want.update(lowest=low, highest=high,
                    lowest_us=next(t for t, v in inside if v == low),
                    highest_us=next(t for t, v in inside if v == high),
                    mean=sum(v for _, v in inside) / len(inside),
                    magnitude=sum(abs(v) for _, v in inside) / len(inside))
    return want


def deltas(cli, folders):
    bad = 0

    def lines(rows, recording, signal):
        return [r for r in rows if r["type"] == "columns"
                and r["recording"] == recording and r["signal"] == signal]

    # The first recording again, its speed's unit mph in place of km/h
    with tempfile.TemporaryDirectory() as scratch:
        copy = os.path.join(scratch, "in-mph")
        os.mkdir(copy)
        for name in ("events.log", "signals.csv"):
            with open(os.path.join(folders[0], name), "rb") as f:
                text = f.read()
            if b"km/h" not in text:
                print(f"FAIL  {name} of the first recording has no km/h")
                bad += 1
            with open(os.path.join(copy, name), "wb") as f:
                f.write(text.replace(b"km/h", b"mph"))
        rows = view(cli, [folders[0], copy],
                    ["--columns", "4", "--signal", "Vehicle Speed",
                     "--signal", "RPM"])
    (speed,) = lines(rows, 1, "Vehicle Speed")
    (rpm,) = lines(rows, 1, "RPM")
    if "delta" in speed or "delta_from" in speed:
        print(f"FAIL  mph less km/h was taken as a delta: {speed}")
        bad += 1
    if "mean" not in speed or speed["mean"] != lines(rows, 0, "Vehicle Speed")[0]["mean"]:
        print(f"FAIL  the relabeled speed lost its means: {speed}")
        bad += 1
    if rpm.get("delta_from") != 0 or any(d != 0 for d in rpm.get("delta", [1])):
        print(f"FAIL  RPM in rpm both sides has no delta of 0: {rpm}")
        bad += 1

    # A signal named twice: no delta from its own recording's line, and
    # the second recording's two lines each take one from the first
    rows = view(cli, folders, ["--align-on", "pull:1", "--columns", "6",
                               "--signal", "RPM", "--signal", "RPM"])
    own = lines(rows, 0, "RPM")
    theirs = lines(rows, 1, "RPM")
    if len(own) != 2 or any("delta" in r or "delta_from" in r for r in own):
        print(f"FAIL  a recording took a delta from itself: {own}")
        bad += 1
    if len(theirs) != 2 or any(r.get("delta_from") != 0 for r in theirs):
        print(f"FAIL  the second recording's lines lack their delta: {theirs}")
        bad += 1
    if bad == 0:
        print("ok    a delta is between one name in one unit in two recordings")
    return 1 if bad else 0


def shifted_copy(folder, scratch, by_us):
    """The recording again, every sample by_us later"""
    copy = os.path.join(scratch, "later")
    os.mkdir(copy)
    with open(os.path.join(folder, "events.log"), "rb") as f:
        events = f.read()
    with open(os.path.join(copy, "events.log"), "wb") as f:
        f.write(events)
    with open(os.path.join(folder, "signals.csv"), "rb") as f:
        head, *rows = f.read().split(b"\n")
    with open(os.path.join(copy, "signals.csv"), "wb") as f:
        f.write(head + b"\n")
        for row in rows:
            if row.strip():
                t, rest = row.split(b",", 1)
                f.write(b"%d,%s\n" % (int(t) + by_us, rest))
    return copy


def shifted(cli, folders):
    bad = zeros = wide = 0
    with tempfile.TemporaryDirectory() as scratch:
        copy = shifted_copy(folders[0], scratch, 500000)
        for n in ["1", "3", "8", "13", "40", "77", "400"]:
            args = ["--align-on", "pull:1", "--columns", n, "--signal", "RPM",
                    "--signal", "Throttle", "--signal", "Vehicle Speed"]
            rows = view(cli, [folders[0], copy], args)
            offsets = [r["offset_us"] for r in rows if r["type"] == "align"]
            if len(offsets) != 2 or offsets[1] - offsets[0] != -500000:
                print(f"FAIL  the copy isn't half a second later: {offsets}")
                return 1
            axis = next(r for r in rows if r["type"] == "axis")
            wide += axis["column_us"] >= 1000000
            theirs = [r for r in rows
                      if r["type"] == "columns" and r["recording"] == 1]
            if len(theirs) != 3:
                print(f"FAIL  --columns {n}: the copy's lines {theirs}")
                return 1
            for r in theirs:
                if r.get("delta_from") != 0:
                    print(f"FAIL  --columns {n}: {r['signal']} has no delta")
                    bad += 1
                    continue
                off = [(c, d) for c, d in enumerate(r["delta"])
                       if d is not None and abs(d) > 1e-9]
                zeros += sum(d is not None for d in r["delta"])
                if off:
                    print(f"FAIL  --columns {n}: {r['signal']} differs from "
                          f"itself half a second later, (column, delta) "
                          f"{off[:6]}")
                    bad += 1
    if bad == 0 and zeros > 500 and wide >= 4:
        print(f"ok    {zeros} deltas of a recording against itself half a "
              f"second later are 0, {wide} zooms in columns of a second or "
              f"more")
        return 0
    print(f"FAIL  {bad} lines differ; {zeros} deltas, {wide} wide zooms")
    return 1


def instant(cli, folders):
    bad = 0
    # A span ending on the first microsecond: Vehicle Speed's sample at 0
    # is inside it, RPM's at 1 ms and Throttle's at 2 ms aren't
    points = samples_of(folders[0])
    rows = view(cli, [folders[0]],
                ["--from", "-1", "--span", "-1:0", "--signal",
                 "Vehicle Speed", "--signal", "RPM", "--signal", "Throttle"])
    lines = {r["signal"]: r for r in rows if r["type"] == "stats"}
    if sorted(lines) != ["RPM", "Throttle", "Vehicle Speed"]:
        print(f"FAIL  the span's stats lines: {lines}")
        return 1
    if not any(t == 0 for t, _ in points["Vehicle Speed"]):
        print("FAIL  the first recording has no speed sample at 0")
        return 1
    for name, r in lines.items():
        want = by_hand(points[name], r["from_us"], r["to_us"])
        # A span from before the recording's start has no value in force
        # at its start
        want["first"] = None
        for key in ("samples", "first", "last", "lowest", "highest",
                    "lowest_us", "highest_us", "mean"):
            if r[key] != want.get(key):
                print(f"FAIL  {name} over -1:0: {key} {r[key]}, by hand "
                      f"{want.get(key)}")
                bad += 1
    if lines["Vehicle Speed"]["samples"] != 1:
        print(f"FAIL  the sample at 0 isn't counted: {lines['Vehicle Speed']}")
        bad += 1
    if lines["RPM"]["samples"] != 0 or lines["Throttle"]["samples"] != 0:
        print(f"FAIL  a sample after 0 is counted in a span ending at 0")
        bad += 1

    # An axis that ends on the first microsecond: the sample there is in
    # the last column, in columns under a second and of a second or more
    for span in (["--from", "-1", "--to", "0"], ["--from", "-8", "--to", "0"]):
        rows = view(cli, [folders[0]], span + [
            "--columns", "4", "--signal", "Vehicle Speed", "--signal", "RPM"])
        got = {r["signal"]: r for r in rows if r["type"] == "columns"}
        speed = got.get("Vehicle Speed", {})
        if speed.get("samples") != [0, 0, 0, 1] or \
                speed.get("lowest") != [None, None, None, 50] or \
                speed.get("mean") != [None, None, None, 50]:
            print(f"FAIL  {' '.join(span)}: the sample at the axis's end, "
                  f"the recording's first: {speed}")
            bad += 1
        if got.get("RPM", {}).get("samples") != [0, 0, 0, 0]:
            print(f"FAIL  {' '.join(span)}: a sample past the axis's end "
                  f"is counted: {got.get('RPM')}")
            bad += 1

    # A text signal's sample at 0 is counted, and counted is all it is
    with tempfile.TemporaryDirectory() as scratch:
        copy = os.path.join(scratch, "noted")
        os.mkdir(copy)
        with open(os.path.join(folders[0], "events.log"), "rb") as f:
            events = f.read()
        with open(os.path.join(copy, "events.log"), "wb") as f:
            f.write(events)
        with open(os.path.join(folders[0], "signals.csv"), "rb") as f:
            head, first, rest = f.read().split(b"\n", 2)
        with open(os.path.join(copy, "signals.csv"), "wb") as f:
            f.write(head + b"\n" + first + b"\n0,Note,as it left,\n" + rest)
        rows = view(cli, [copy], ["--from", "-1", "--span", "-1:0",
                                  "--signal", "Note"])
    (note,) = [r for r in rows if r["type"] == "stats"]
    if note["samples"] != 1 or any(
            note[key] is not None
            for key in ("first", "last", "lowest", "highest", "lowest_us",
                        "highest_us", "mean")):
        print(f"FAIL  a text signal's sample at 0: {note}")
        bad += 1
    if bad == 0:
        print("ok    a span ending at 0 holds the sample there and no later "
              "one")
    return 1 if bad else 0


def past(cli, folders):
    bad = 0
    # The first recording has two pulls: its third is none, so it has no
    # place on the axis, and the second recording's first is still drawn
    rows = view(cli, folders, ["--align-on", "pull:3,1", "--columns", "4",
                               "--signal", "RPM"])
    aligns = {r["recording"]: r for r in rows if r["type"] == "align"}
    columns = [r for r in rows if r["type"] == "columns"]
    none = aligns.get(0, {})
    if none.get("found") is not False or none.get("host_us") is not None \
            or none.get("offset_us") is not None:
        print(f"FAIL  a third pull was found in two: {none}")
        bad += 1
    if aligns.get(1, {}).get("found") is not True:
        print(f"FAIL  the second recording's first pull: {aligns.get(1)}")
        bad += 1
    if [r["recording"] for r in columns] != [1]:
        print(f"FAIL  the columns lines' recordings: "
              f"{[r['recording'] for r in columns]}")
        bad += 1
    elif "delta" in columns[0] or "delta_from" in columns[0]:
        print(f"FAIL  a delta from a recording that isn't drawn: {columns[0]}")
        bad += 1
    # The second pull is there: the count is asked before the pulls
    rows = view(cli, folders, ["--align-on", "pull:2,1", "--columns", "4",
                               "--signal", "RPM"])
    found = [r["found"] for r in rows if r["type"] == "align"]
    if found != [True, True]:
        print(f"FAIL  pull:2,1 found {found}")
        bad += 1
    if bad == 0:
        print("ok    a pull past a recording's pulls leaves it off the axis, "
              "the other drawn")
    return 1 if bad else 0


# The first ask's hold (HAVNE_CLI_EXPORT_HOLD_MS, tests only): long enough
# that an end within half of it is the interrupt's
HOLD_MS = 20000
HELD_WAIT_S = 30


# A second call's case: the first call's hold runs out, the second's is
# interrupted
SECOND_HOLD_MS = 3000


def interrupted_view(cli, args, second=False):
    """view args held at its first search's ask (with second, at the first
    ask of that search's second call), then interrupted: None, a failure's
    words, or "skip" with no console"""
    env = dict(os.environ)
    hold_ms = SECOND_HOLD_MS if second else HOLD_MS
    env["HAVNE_CLI_EXPORT_HOLD_MS"] = str(hold_ms)
    kw = {"stdout": subprocess.PIPE, "stderr": subprocess.PIPE,
          "stdin": subprocess.DEVNULL, "env": env}
    if os.name == "nt":
        kw["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
    p = subprocess.Popen([cli, "view"] + args, **kw)
    held = []
    reader = threading.Thread(target=lambda: held.append(p.stderr.readline()))
    reader.start()
    reader.join(HELD_WAIT_S)
    if reader.is_alive() or not held or \
            not held[0].startswith(b"havne-cli: holding the view's first"):
        p.kill()
        _, err = p.communicate()
        reader.join()
        return (f"didn't hold at the view's first ask within {HELD_WAIT_S} "
                f"s: exit {p.returncode}, "
                f"{(held[0] if held else b'') + err!r}")
    if second:
        reader = threading.Thread(
            target=lambda: held.append(p.stderr.readline()))
        reader.start()
        reader.join(HELD_WAIT_S)
        if reader.is_alive() or len(held) < 2 or not held[1].startswith(
                b"havne-cli: holding the view's second search's first ask"):
            p.kill()
            out, err = p.communicate()
            reader.join()
            return (f"didn't hold at the second call's first ask within "
                    f"{HELD_WAIT_S} s: exit {p.returncode}, "
                    f"{b''.join(held[1:]) + err!r}")
    try:
        p.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt"
                      else signal.SIGINT)
    except OSError as e:
        p.kill()
        p.communicate()
        print(f"skip  no console to send the interrupt through: {e}")
        return "skip"
    sent = time.monotonic()
    try:
        out, err = p.communicate(timeout=HOLD_MS / 2000)
    except subprocess.TimeoutExpired:
        p.kill()
        p.communicate()
        return f"still running {HOLD_MS / 2000:.0f} s after the interrupt"
    took = time.monotonic() - sent
    lines = [json.loads(l) for l in out.decode("utf-8").splitlines()]
    if p.returncode != 1 or not lines or \
            lines[-1] != {"type": "end", "reason": "interrupted"}:
        return (f"exit {p.returncode}, lines {lines}, "
                f"{err.decode('utf-8', 'replace')}")
    found = [l["type"] for l in lines
             if l["type"] in ("align", "stretch", "axis", "columns", "error")]
    if found:
        return f"an interrupted view wrote {found}"
    if second and took > hold_ms / 2000:
        return f"ended {took:.2f} s after the interrupt: the hold ran out"
    where = "its second call" if second else "its first search"
    print(f"ok    view {' '.join(args[1:])}: interrupted in {where}, ended "
          f"{took:.2f} s after it")
    return None


def interrupt(cli, folders):
    """Each of view's searches interrupted at its first ask"""
    bad = 0
    for args, second in (([folders[0], "--stretches", "pulls"], False),
                         ([folders[0], "--align-on", "pull:1"], False),
                         ([folders[0], "--align-on", "rise:RPM:3000"], False),
                         ([folders[0], "--stretches", "pulls"], True),
                         ([folders[0], "--align-on", "pull:1"], True)):
        why = interrupted_view(cli, args, second)
        if why == "skip":
            return 77
        if why is not None:
            print(f"FAIL  view {' '.join(args[1:])}"
                  f"{' (second call)' if second else ''}: {why}")
            bad += 1
    return 1 if bad else 0


def main(argv):
    modes = {"once": once, "deltas": deltas, "shifted": shifted,
             "instant": instant, "past": past, "interrupt": interrupt}
    if len(argv) != 5 or argv[1] not in modes:
        print(__doc__ or "see the header", file=sys.stderr)
        return 2
    return modes[argv[1]](argv[2], argv[3:5])


if __name__ == "__main__":
    sys.exit(main(sys.argv))
