import json
import os
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

sys.dont_write_bytecode = True
from cli_kit import (Emulator, held_at, of_type, rows_of, run, run_modes,  # noqa: E402
                     run_text, send_interrupt, spawn)

HERE = Path(__file__).resolve().parent
REPLAY = HERE / "fixtures" / "replay" / "2026-10-25-engine-start"
LABEL = "abcdefghijklmnopqrstuvwxyz1"
RPM = "41 0C 1F 40"


def recorded(root, rows, log=None):
    folder = Path(root)
    folder.mkdir(exist_ok=True)
    text = "".join(f"{t},{t},0x7E8,0x0,{data}\n" for t, data in rows)
    (folder / "frames.csv").write_text("host_us,timestamp_us,id,flags,data\n" + text, "utf-8", newline="\n")
    if log is not None:
        (folder / "events.log").write_text("ecuio session recording, format 4 (ADR-0049)\n" + log, "utf-8",
                                           newline="\n")
    return "replay://" + folder.as_posix()


def temp():
    return tempfile.TemporaryDirectory(prefix="havne-cli-case-")


def label(cli):
    own = {"havne_signals": 1, "name": "Long label", "source": {"name": "t"}, "extends": "obd2",
           "ecus": [{"id": "pcm", "rx": "7E8"}],
           "signals": [{"key": "standstill", "name": "Standstill", "ecu": "pcm",
                        "read": {"service": "01", "number": "0D"}, "field": {"byte": 0, "bits": 8},
                        "kind": "enum", "values": {"0": LABEL}, "group": "vehicle"}]}
    with temp() as d:
        path = Path(d, "own.json")
        path.write_text(json.dumps(own), "utf-8", newline="\n")
        code, rows, err = run(cli, ["stream", f"replay://{REPLAY.as_posix()}?speed=max&from=100&to=102",
                                    "--signals", path, "--values", "--count", "40"], timeout=60)
    got = [v["label"] for r in of_type(rows, "values") for v in r["values"] if "label" in v]
    if code != 0 or not got or any(g != LABEL for g in got):
        return f"values labels {sorted(set(got))!r}, exit {code} {err!r}"
    return 0


def triage_text(cli):
    code, out, err = run_text(cli, ["triage", "mock://x", "--text", "--plugin", "missing.havne"])
    if code != 3 or out != "" or '"type":"error"' not in err:
        return f"exit {code} stdout {out!r} stderr {err!r}"
    return 0


def min_sweep(cli):
    results = []
    with temp() as root:
        for name, header in (("sweep", "min sweep  2000 ms\n"), ("sweep-\u00e9\u00fc", "min sweep  2000 ms\n"),
                             ("plain", "")):
            recorded(Path(root, name), [(t, RPM) for t in (0, 100000, 200000, 2700000, 2800000)],
                     header + "\n10:00:00.000  +0.000  note  start\n")
            code, rows, err = run(cli, ["info", Path(root, name)], timeout=60)
            summary = of_type(rows, "summary")
            if code != 0 or len(summary) != 1:
                return f"info {name}: exit {code} {err!r}"
            results += summary
    swept, accent, bare = results
    if accent != swept:
        return f"in a non-ASCII folder: {accent} not {swept}"
    if swept.get("min_sweep_us") != 2000000 or swept["gap_us"] != 1000000 or swept["findings"]["gap"] != 0:
        return f"with a min sweep: {swept}"
    if "min_sweep_us" in bare or bare["findings"]["gap"] != 1:
        return f"without one: {bare}"
    return 0


def terms_full(cli):
    if not os.path.exists("/dev/full"):
        return 77
    with open("/dev/full", "wb") as full:
        done = subprocess.run([cli, "plugins", "terms", str(HERE / "fixtures" / "plugins" / "talker3.json")],
                              stdout=full, stderr=subprocess.PIPE, timeout=60)
    return 0 if done.returncode == 1 else f"exit {done.returncode} {done.stderr!r}"


def uds_none(cli):
    with temp() as root:
        code, out, err = run_text(cli, ["clear", recorded(root, [(0, "41 55 80")]) + "?profile=obd2&speed=max",
                                        "--uds", "--yes"], timeout=60)
    ends = of_type(rows_of(out), "end")
    if code != 1 or "named by --ecu" in err or "no module of its own" not in err \
            or not ends or ends[-1].get("reason") != "nothing-read":
        return f"exit {code} {err!r} end {ends!r}"
    return 0


def torn(cli):
    whole = [(t, RPM) for t in (0, 10000, 20000)]
    for rows_in, want in ((whole + [(30000, "41 0C")], 1), (whole, None)):
        with temp() as root:
            uri = recorded(root, rows_in)
            if want:
                path = Path(root, "frames.csv")
                path.write_bytes(path.read_bytes().rstrip(b"\n"))
            code, rows, err = run(cli, ["stream", uri + "?speed=max"], timeout=20)
        replay = of_type(rows, "session")[0]["replay"]
        if code != 0 or replay.get("frames") != 3 or replay.get("rows_torn") != want or \
                len(of_type(rows, "frame")) != 3 or rows[-1].get("reason") != "replay-end":
            return f"want rows_torn {want}: exit {code} {replay} {rows[-1]} {err!r}"
    return 0


def absent(cli):
    bank1 = 11000 + 0x55 * 8
    with temp() as root:
        uri = recorded(root, [(10000 * i, "41 55 80") for i in range(6)])
        code, rows, err = run(cli, ["stream", uri + "?profile=obd2&speed=max", "--values"], timeout=20)
    values = [v.get("id") for r in of_type(rows, "values") for v in r["values"]]
    gone = [r.get("ids") for r in of_type(rows, "absent")]
    if code != 0 or gone != [[bank1 + 1]] or bank1 not in values or rows[-1].get("reason") != "replay-end":
        return f"exit {code}, absent {gone}, want {bank1 + 1}; values of {set(values)}; {rows[-1:]} {err!r}"
    return 0


def named(cli):
    code, rows, err = run(cli, ["stream", "mock://x?profile=obd2", "--values", "--count", "1"], timeout=60)
    (found,) = [s for s in of_type(rows, "signals")[0]["signals"] if s["name"] == "O2 S1 Voltage"]
    with temp() as root:
        uri = recorded(root, [(100000 * i, RPM) for i in range(4)],
                       "\n10:00:00.000  +0.000  note  start\n"
                       f"10:00:00.150  +0.150  named  {found['key']}  O2 B1S1 Voltage\n")
        code, rows, err = run(cli, ["stream", uri + "/frames.csv?profile=obd2&speed=max", "--values"], timeout=60)
    labels = of_type(rows, "label")
    want = {"type": "label", "id": found["id"], "key": found["key"], "label": "O2 B1S1 Voltage"}
    if code != 0 or len(labels) != 1 or not isinstance(labels[0].pop("t_us", None), int) or labels[0] != want:
        return f"label lines {labels} unlike {want}, exit {code} {err!r}"
    return 0


def cut(cli, command):
    total = 30000
    with temp() as root:
        uri = recorded(Path(root, "rec"), [(5000000 + 1000 * i, RPM) for i in range(total)])
        path = Path(root, "rec", "frames.csv")
        args, started = (["stream", uri], b'{"type":"frame"') if command == "stream" else \
            (["log", uri + "?profile=obd2", str(Path(root, "log")), "--signal", "RPM"], b'{"type":"focus"')
        Path(root, "log").mkdir()
        p = subprocess.Popen([cli] + args, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        limit = threading.Timer(25, p.kill)
        limit.start()
        lines, was_cut = [], False
        for line in p.stdout:
            lines.append(line)
            if not was_cut and line.startswith(started):
                was_cut = True
                with open(path, "r+b") as f:
                    f.truncate(4000)
        code = p.wait()
        limit.cancel()
    frames = sum(b'"type":"frame"' in line for line in lines)
    if code != 0 or not was_cut or not lines[-1].startswith(b'{"type":"end","reason":"recording-changed"') or \
            not any(line.startswith(b'{"type":"health","code":16,') for line in lines) or frames >= total:
        return f"exit {code} (past 25 s it is killed), {frames} frames, last {lines[-1:]}"
    return 0


def one_variant(cli):
    core = run_text(cli, ["--version"])[1].split()[1].split("-")[0]
    signal = {"key": "pcm_did", "name": "PCM DID", "ecu": "pcm", "read": {"service": "22", "number": "F40D"},
              "field": {"byte": 0}}
    plugin = {"havne_plugin": 1, "id": "one", "name": "One", "version": "1.0.0", "requires": {"core": core},
              "source": {"name": "t"}, "tiers": ["data"], "ecus": [{"id": "pcm", "rx": "7E8"}],
              "variants": [{"id": "base", "files": ["a.json"]}],
              "files": {"a.json": {"havne_signals": 1, "extends": "obd2", "signals": [signal]}}}
    with temp() as root:
        package = Path(root, "one.havne-plugin.json")
        package.write_text(json.dumps(plugin), "utf-8")
        for args in (["stream", "mock://demo"], ["log", "mock://demo", root, "--signal", "RPM"]):
            code, rows, err = run(cli, args + ["--plugin", package, "--seconds", "1"], timeout=60)
            profiles = [s.get("profile") for s in of_type(rows, "session")]
            if code != 0 or profiles != ["plugin.one.base"]:
                return f"{args[0]}: exit {code}, profiles {profiles}, {err!r}"
    return 0


def awake(cli):
    refused = "havne-cli: couldn't keep the host awake: "

    def opened(args):
        code, rows, err = run(cli, args, timeout=60)
        line = next((r for r in of_type(rows, "session") if "ecu" not in r), None)
        if code != 0 or line is None:
            raise SystemExit(f"{args}: exit {code} {line!r} {err!r}")
        return line.get("awake"), refused in err

    emulator = Emulator(cli)
    try:
        with temp() as root:
            live = ["log", f"elm327://127.0.0.1:{emulator.port}", root, "--signal", "RPM", "--seconds", "1"]
            got = [opened(live), opened(live + ["--allow-sleep"]), opened(["stream", "mock://", "--count", "1"])]
    finally:
        emulator.end()
    if got[0] not in ((True, False), (False, True)) or got[1:] != [(False, False), (None, False)]:
        return f"(awake, refusal said) live, --allow-sleep, mock: {got}"
    return 0


def clock(cli):
    slack = 1000000
    anchor = ("t0_utc_us", "t0_utc_within_us", "clock")
    name = {"win32": "QueryPerformanceCounter", "darwin": "CLOCK_MONOTONIC_RAW"}.get(sys.platform, "CLOCK_BOOTTIME")
    before = int(time.time() * 1e6)
    code, rows, err = run(cli, ["stream", "mock://", "--count", "1"])
    after = int(time.time() * 1e6)
    t0, within, said = (rows[0].get(k) for k in anchor)
    if code != 0 or rows[0].get("type") != "start" or rows[0].get("schema") != 1 or said != name or \
            type(t0) is not int or not before - slack <= t0 <= after + slack or \
            type(within) is not int or not 0 <= within <= after - before + slack:
        return f"a mock's start line in {before} to {after}: exit {code} {rows[0]} {err!r}"
    for uri, want in ((f"replay://{REPLAY.as_posix()}?speed=max", 0), ("mock://?speed=2", 3)):
        code, rows, err = run(cli, ["stream", uri, "--count", "1"])
        if code != want or rows[0].get("type") != "start" or any(k in rows[0] for k in anchor):
            return f"{uri} carries an anchor: exit {code} {rows[0]} {err!r}"
    return 0


def enhanced_interrupt(cli):
    p = spawn([cli, "enhanced-codes", "mock://golden"], HAVNE_CLI_EXPORT_HOLD_MS="20000")
    said = held_at(p, b"havne-cli: holding the enhanced-codes's", 30)
    if said is not None:
        return f"didn't hold within 30 s: exit {p.returncode}, {said!r}"
    got = send_interrupt(p, 10)
    if isinstance(got, str):
        return 77 if got == "skip" else got
    rows = rows_of(got[0].decode("utf-8"))
    if p.returncode != 1 or [r["type"] for r in rows] != ["start", "session", "end"] or \
            rows[-1] != {"type": "end", "reason": "interrupted"}:
        return f"exit {p.returncode}, {rows}, {got[1]!r}"
    return 0


def deadline(cli, dll):
    # trap: the open is held past this run's limit, so an exit at all is the CLI's own deadline
    env = dict(os.environ, HAVNE_CLI_CONNECT_MS="500", ECUIO_FAKE_OPEN_DELAY_MS="60000", ECUIO_SUR_OPEN_MS="120000")
    with temp() as root:
        for args in (["stream", f"j2534://{dll}"], ["log", f"j2534://{dll}", str(Path(root, "log"))]):
            code, rows, err = run(cli, args + ["--seconds", "1"], env=env, timeout=50)
            if code != 3 or rows[0].get("type") != "start" or \
                    "the connect didn't finish within 1 s" not in json.dumps(of_type(rows, "error")):
                return f"{args[0]}: exit {code} {rows} {err!r}"
    return 0


MODES = {"label": label, "triage-text": triage_text, "min-sweep": min_sweep, "terms-full": terms_full,
         "uds-none": uds_none, "torn": torn, "absent": absent, "named": named,
         "cut-stream": lambda cli: cut(cli, "stream"), "cut-log": lambda cli: cut(cli, "log"),
         "one-variant": one_variant, "awake": awake, "clock": clock, "enhanced-interrupt": enhanced_interrupt}


if __name__ == "__main__":
    here = {n: (lambda f=f: f(sys.argv[1])) for n, f in MODES.items()}
    if len(sys.argv) > 2:
        here["deadline"] = lambda: deadline(sys.argv[1], sys.argv[2])
    sys.exit(run_modes(here, ",".join(here), 4))
