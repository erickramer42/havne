
import json
import os
import subprocess
import sys
import tempfile
import time

from cli_kit import (INTERRUPT, held_at, no_console, run_modes, send_interrupt,
                     spawn)
from cli_transfer_kit import LOG, partial_left

HOLD_MS = 20000
HELD_WAIT_S = 30

TWICE_WITHIN_S = 2

def twice(cli, args, where):
    p = spawn([cli] + args, HAVNE_CLI_EXPORT_HOLD_MS=str(HOLD_MS),
              HAVNE_CLI_EXPORT_HOLD_DEAF="1000")
    if held_at(p, b"havne-cli: holding the " + where + b"'s",
               HELD_WAIT_S) is not None:
        return f"didn't hold at the {where.decode()} within {HELD_WAIT_S} s"
    try:
        p.send_signal(INTERRUPT)
        time.sleep(0.5)
        if p.poll() is not None:
            return f"the first interrupt ended it (exit {p.returncode}): the hold isn't deaf"
        p.send_signal(INTERRUPT)
    except OSError as e:
        return no_console(p, e)
    sent = time.monotonic()
    try:
        out, err = p.communicate(timeout=TWICE_WITHIN_S)
    except subprocess.TimeoutExpired:
        p.kill()
        p.communicate()
        return f"still running {TWICE_WITHIN_S} s after the second interrupt"
    lines = [json.loads(l) for l in out.decode("utf-8").splitlines()]
    if p.returncode != 1 or not lines or \
            lines[-1] != {"type": "end", "reason": "interrupted"}:
        return (f"exit {p.returncode}, lines {lines}, "
                f"{err.decode('utf-8', 'replace')}")
    print(f"ok    {case_name(args)}: a second interrupt ended it "
          f"{time.monotonic() - sent:.2f} s after it")
    return None

def interrupt_twice(cli, recording):
    with tempfile.TemporaryDirectory(prefix="havne-cli-int2-") as root:
        log = os.path.join(root, "bus.log")
        with open(log, "w", encoding="utf-8", newline="\n") as f:
            f.write(LOG)
        cases = [
            (["import", "candump", log, os.path.join(root, "from-log")], b"import"),
            (["export", recording, os.path.join(root, "out.pcapng"),
              "--format", "pcapng"], b"export"),
            (["health", recording, os.path.join(root, "report.json"),
              "--format", "json"], b"health report"),
        ]
        failed = 0
        for args, where in cases:
            why = twice(cli, args, where)
            if why == "skip":
                return 77
            if why is not None:
                print(f"FAIL  {case_name(args)}: {why}")
                failed += 1
    if failed:
        return 1
    print("ok    a second interrupt ends an export, an import and a "
          "recording's health report at once")
    return 0

TAIL_MS = 1500

def late(cli, args, where, result, made):
    p = spawn([cli] + args, HAVNE_CLI_EXPORT_TAIL_HOLD_MS=str(TAIL_MS))
    said = held_at(p, b"havne-cli: holding after the " + where, HELD_WAIT_S)
    if said is not None:
        return (f"didn't hold after the {where.decode()}'s call within "
                f"{HELD_WAIT_S} s: exit {p.returncode}, {said!r}")
    try:
        p.send_signal(INTERRUPT)
        time.sleep(0.3)
        if p.poll() is None:
            p.send_signal(INTERRUPT)
    except OSError as e:
        return no_console(p, e)
    try:
        out, err = p.communicate(timeout=TAIL_MS / 1000 + 20)
    except subprocess.TimeoutExpired:
        p.kill()
        p.communicate()
        return "still running long after its hold"
    lines = [json.loads(l) for l in out.decode("utf-8").splitlines()]
    types = [l["type"] for l in lines]
    if p.returncode != 0 or types != ["start", result]:
        return (f"exit {p.returncode}, lines {lines}, "
                f"{err.decode('utf-8', 'replace')}")
    if made is not None and (not os.path.exists(made) or partial_left(made)):
        return f"{os.path.basename(made)} isn't whole in place"
    print(f"ok    {case_name(args)}: two interrupts after core's call "
          f"changed nothing")
    return None

def canceled_late(cli, recording, root):
    out_csv = os.path.join(root, "late-check.csv")
    p = spawn([cli, "export", recording, out_csv, "--format", "csv",
               "--signal", "Engine RPM"],
              HAVNE_CLI_EXPORT_HOLD_MS=str(HOLD_MS),
              HAVNE_CLI_EXPORT_TAIL_HOLD_MS=str(TAIL_MS))

    def no_line(prefix):
        said = held_at(p, prefix, HELD_WAIT_S)
        if said is None:
            return None
        return f"no {prefix.decode()!r} within {HELD_WAIT_S} s: {said!r}"

    why = no_line(b"havne-cli: holding the column check's first ask")
    if why:
        return why
    try:
        p.send_signal(INTERRUPT)
    except OSError as e:
        return no_console(p, e)
    why = no_line(b"havne-cli: holding after the column check's call")
    if why:
        return why
    second_at = time.monotonic()
    p.send_signal(INTERRUPT)
    try:
        out, err = p.communicate(timeout=TAIL_MS / 1000 + 20)
    except subprocess.TimeoutExpired:
        p.kill()
        p.communicate()
        return "still running long after its hold"
    waited = time.monotonic() - second_at
    lines = [json.loads(l) for l in out.decode("utf-8").splitlines()]
    if p.returncode != 1 or [l["type"] for l in lines] != ["start", "end"]             or lines[1] != {"type": "end", "reason": "interrupted"}:
        return (f"exit {p.returncode}, lines {lines}, "
                f"{err.decode('utf-8', 'replace')}")
    if waited < TAIL_MS / 1000 - 0.5:
        return (f"ended {waited:.2f} s into a {TAIL_MS / 1000:.0f} s hold: "
                f"the second interrupt ended it")
    if os.path.exists(out_csv) or partial_left(out_csv):
        return f"something was left beside {os.path.basename(out_csv)}"
    print("ok    export --signal: a second interrupt after the canceled "
          "column check changed nothing")
    return None

def interrupt_late(cli, recording):
    with tempfile.TemporaryDirectory(prefix="havne-cli-int3-") as root:
        log = os.path.join(root, "bus.log")
        with open(log, "w", encoding="utf-8", newline="\n") as f:
            f.write(LOG)
        cases = [
            (["import", "candump", log, os.path.join(root, "from-log")],
             b"import", "imported", os.path.join(root, "from-log")),
            (["export", recording, os.path.join(root, "out.csv"),
              "--format", "csv"], b"export", "exported",
             os.path.join(root, "out.csv")),
            (["export", recording, "--format", "csv", "--estimate"],
             b"estimate", "estimate", None),
            (["health", recording, os.path.join(root, "report.json"),
              "--format", "json"], b"health report", "health",
             os.path.join(root, "report.json")),
        ]
        failed = 0
        for args, where, result, made in cases:
            why = late(cli, args, where, result, made)
            if why == "skip":
                return 77
            if why is not None:
                print(f"FAIL  {case_name(args)}: {why}")
                failed += 1
        why = canceled_late(cli, recording, root)
        if why == "skip":
            return 77
        if why is not None:
            print(f"FAIL  export --signal: {why}")
            failed += 1
    if failed:
        return 1
    print("ok    interrupts after core's call leave an export, its sizing, "
          "an import and a recording's health report as they ended")
    return 0

def interrupted(cli, args, where):
    p = spawn([cli] + args, HAVNE_CLI_EXPORT_HOLD_MS=str(HOLD_MS))
    said = held_at(p, b"havne-cli: holding the " + where + b"'s", HELD_WAIT_S)
    if said is not None:
        return (f"didn't hold at the {where.decode()} within "
                f"{HELD_WAIT_S} s: exit {p.returncode}, {said!r}")
    got = send_interrupt(p, HOLD_MS / 2000)
    if isinstance(got, str):
        return got
    out, err, took = got
    lines = [json.loads(l) for l in out.decode("utf-8").splitlines()]
    if p.returncode != 1 or not lines or \
            lines[-1] != {"type": "end", "reason": "interrupted"}:
        return (f"exit {p.returncode}, lines {lines}, "
                f"{err.decode('utf-8', 'replace')}")
    if any(l["type"] in ("exported", "estimate", "imported", "health",
                         "health_failed", "error")
           for l in lines):
        return f"an interrupted run says more than its end: {lines}"
    print(f"ok    {case_name(args)}: interrupted, ended {took:.2f} s after it")
    return None

def case_name(args):
    return args[0] + " " + " ".join(args[args.index("--format"):]) \
        if "--format" in args else " ".join(args[:2])

def interrupt(cli, recording):
    with tempfile.TemporaryDirectory(prefix="havne-cli-int-") as root:
        log = os.path.join(root, "bus.log")
        with open(log, "w", encoding="utf-8", newline="\n") as f:
            f.write(LOG)
        values = os.path.join(root, "values.csv")
        with open(values, "w", encoding="utf-8", newline="\n") as f:
            f.write("t,Engine Speed\n0,800\n1,810\n")
        cmap = os.path.join(root, "map.json")
        with open(cmap, "w", encoding="utf-8", newline="\n") as f:
            json.dump({"havne_column_map": 1,
                       "time": {"column": "t", "unit": "s"},
                       "signals": [{"column": "Engine Speed", "name": "RPM",
                                    "unit": "rpm"}]}, f)
        cases = [
            (["import", "candump", log, os.path.join(root, "from-log")],
             os.path.join(root, "from-log"), b"import"),
            (["import", "csv", values, os.path.join(root, "from-csv"),
              "--map", cmap], os.path.join(root, "from-csv"), b"import"),
            (["export", recording, os.path.join(root, "out.pcapng"),
              "--format", "pcapng"], os.path.join(root, "out.pcapng"),
             b"export"),
            (["export", recording, os.path.join(root, "copy"),
              "--format", "folder"], os.path.join(root, "copy"), b"export"),
            (["export", recording, "--format", "csv", "--estimate"], None,
             b"export"),
            (["export", recording, os.path.join(root, "out.csv"),
              "--format", "csv", "--signal", "Engine RPM"],
             os.path.join(root, "out.csv"), b"column check"),
            (["export", recording, "--format", "csv", "--estimate",
              "--signal", "Engine RPM"], None, b"column check"),
            (["export", recording, os.path.join(root, "grid.csv"),
              "--format", "csv", "--rows", "100"],
             os.path.join(root, "grid.csv"), b"interval check"),
            (["health", recording, os.path.join(root, "report.json"),
              "--format", "json"], os.path.join(root, "report.json"),
             b"health report"),
        ]
        failed = 0
        for args, made, where in cases:
            why = interrupted(cli, args, where)
            if why == "skip":
                return 77
            if why is None and made is not None and (
                    os.path.exists(made) or partial_left(made)):
                why = (f"something was left at or beside "
                       f"{os.path.basename(made)}: {os.listdir(root)}")
            if why is not None:
                print(f"FAIL  {case_name(args)}: {why}")
                failed += 1
    if failed:
        return 1
    print("ok    an interrupt stops an export, its sizing, an import and a "
          "recording's health report, leaving nothing")
    return 0

if __name__ == "__main__":
    spec, cli, recording = sys.argv[1], sys.argv[2], sys.argv[3]
    sys.exit(run_modes({"interrupt": lambda: interrupt(cli, recording),
                        "interrupt-twice": lambda: interrupt_twice(cli, recording),
                        "interrupt-late": lambda: interrupt_late(cli, recording)},
                       spec))
