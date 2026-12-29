import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
from cli_kit import of_type, run, run_modes, run_text  # noqa: E402

HERE = Path(__file__).resolve().parent
REPLAY = HERE / "fixtures" / "replay" / "2026-10-25-engine-start"
LABEL = "abcdefghijklmnopqrstuvwxyz1"


def label(cli):
    """A 27-byte enum label is in every values line whole"""
    own = {
        "havne_signals": 1, "name": "Long label",
        "source": {"name": "Written by hand for Havne's tests"},
        "extends": "obd2",
        "ecus": [{"id": "pcm", "rx": "7E8"}],
        "signals": [{
            "key": "standstill", "name": "Standstill", "ecu": "pcm",
            "read": {"service": "01", "number": "0D"},
            "field": {"byte": 0, "bits": 8}, "kind": "enum",
            "values": {"0": LABEL}, "group": "vehicle"}],
    }
    with tempfile.TemporaryDirectory(prefix="havne-cli-label-") as d:
        path = os.path.join(d, "own.json")
        Path(path).write_text(json.dumps(own), "utf-8", newline="\n")
        uri = f"replay://{REPLAY.as_posix()}?speed=max&from=100&to=102"
        code, rows, err = run(cli, ["stream", uri, "--signals", path, "--values",
                                    "--count", "40"], timeout=60)
    got = [v["label"] for r in of_type(rows, "values") for v in r["values"]
           if "label" in v]
    if code != 0 or not got or any(g != LABEL for g in got):
        return f"values labels {sorted(set(got))!r}, exit {code} {err!r}"
    return 0


def triage_text(cli):
    """--text keeps standard output for the text: a refused plugin's lines
    go to standard error"""
    code, out, err = run_text(cli, ["triage", "mock://x", "--text", "--plugin",
                                    "missing.havne"])
    if code != 3 or out != "" or '"type":"error"' not in err:
        return f"exit {code} stdout {out!r} stderr {err!r}"
    return 0


def frames_folder(root, name, header):
    folder = Path(root, name)
    folder.mkdir()
    frames = "host_us,timestamp_us,id,flags,data\n"
    for t in (0, 100000, 200000, 2700000, 2800000):
        frames += f"{t},{t},0x7E8,0x0,41 0C 1F 40\n"
    (folder / "frames.csv").write_text(frames, "utf-8", newline="\n")
    (folder / "events.log").write_text(
        "ecuio session recording, format 4 (ADR-0049)\n" + header + "\n"
        "10:00:00.000  +0.000  note  start\n", "utf-8", newline="\n")
    return folder


def min_sweep(cli):
    """The summary names the minimum sweep time a recording adds to the gap
    limit: a 2.5 s silence is no gap past a 2 s sweep, and is one without;
    the same from a folder with a non-ASCII name"""
    with tempfile.TemporaryDirectory(prefix="havne-cli-sweep-") as root:
        kept = frames_folder(root, "sweep", "min sweep  2000 ms\n")
        accented = frames_folder(root, "sweep-\u00e9\u00fc", "min sweep  2000 ms\n")
        plain = frames_folder(root, "plain", "")
        results = []
        for folder in (kept, accented, plain):
            code, rows, err = run(cli, ["info", str(folder)], timeout=60)
            summary = of_type(rows, "summary")
            if code != 0 or len(summary) != 1:
                return f"info {folder.name}: exit {code} {err!r}"
            results.append(summary[0])
    swept, accent, bare = results
    if accent != swept:
        return f"in a non-ASCII folder: {accent} not {swept}"
    if swept.get("min_sweep_us") != 2000000 or swept["gap_us"] != 1000000 \
            or swept["findings"]["gap"] != 0:
        return f"with a min sweep: {swept}"
    if "min_sweep_us" in bare or bare["findings"]["gap"] != 1:
        return f"without one: {bare}"
    return 0


def terms_full(cli):
    """A terms text that can't be written is exit 1, not 0"""
    if not os.path.exists("/dev/full"):
        return 77
    package = HERE / "fixtures" / "plugins" / "talker3.json"
    with open("/dev/full", "wb") as full:
        done = subprocess.run([cli, "plugins", "terms", str(package)],
                              stdout=full, stderr=subprocess.PIPE, timeout=60)
    if done.returncode != 1:
        return f"exit {done.returncode} {done.stderr!r}"
    return 0


def uds_none(cli):
    """clear --uds on a session with no module of its own: no --ecu is blamed"""
    with tempfile.TemporaryDirectory(prefix="havne-cli-uds-") as folder:
        Path(folder, "frames.csv").write_text(
            "host_us,timestamp_us,id,flags,data\n0,0,0x7E8,0x0,41 55 80\n",
            "utf-8", newline="\n")
        uri = f"replay://{Path(folder).as_posix()}?profile=obd2&speed=max"
        code, out, err = run_text(cli, ["clear", uri, "--uds", "--yes"],
                                  timeout=60)
    rows = [json.loads(x) for x in out.splitlines() if x.strip()]
    ends = of_type(rows, "end")
    if code != 1 or "named by --ecu" in err or "no module of its own" not in err \
            or not ends or ends[-1].get("reason") != "nothing-read":
        return f"exit {code} {err!r} end {ends!r}"
    return 0


MODES = {"label": label, "triage-text": triage_text, "min-sweep": min_sweep,
         "terms-full": terms_full, "uds-none": uds_none}


def main():
    spec, cli = sys.argv[1], sys.argv[2]
    return run_modes({n: (lambda f=f: f(cli)) for n, f in MODES.items()}, spec)


if __name__ == "__main__":
    sys.exit(main())
