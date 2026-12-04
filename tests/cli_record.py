# File/layer: tests/cli_record.py | test-only, Python 3.8+, no packages
# Testing: HARNESS (ctest CliRecordTest.*): havne-cli stream --record
#          (ADR-0049) from outside the process
#
#   python tests/cli_record.py replay <havne-cli> <fixture folder> <golden.jsonl> <golden folder> [--update]
#   python tests/cli_record.py marks <havne-cli>
#   python tests/cli_record.py hang <havne-cli> <fake_j2534.dll>    (Windows)
#
# replay: the fixture through obd2 to its last frame, recorded under
# --label; the stream's own lines (frames and values left to the other
# goldens) against golden.jsonl, the folder against the golden folder
# (recording_compare.py) and its frames.csv against the fixture's.
# marks: lines on standard input are markers, a mark line each, in order.
# hang: an interrupt while the session's close hangs still ends
# the recording whole, 2 s on. --update rewrites both goldens from the
# run.

import csv
import json
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True  # no __pycache__ beside the tests
import golden  # noqa: E402
from cli_kit import the_folder  # noqa: E402
import recording_compare  # noqa: E402

IGNORED = {"core", "folder"}


def run(cli, args, stdin=b""):
    done = subprocess.run([cli] + args, input=stdin, capture_output=True)
    rows = golden.parse(done.stdout.decode("utf-8"), "stdout")
    return done.returncode, rows, done.stderr.decode("utf-8", "replace")


def replay(cli, fixture, golden_lines, golden_folder, rewrite):
    with tempfile.TemporaryDirectory(prefix="havne-cli-record-") as root:
        uri = f"replay://{Path(fixture).as_posix()}?profile=obd2&speed=max"
        code, rows, err = run(cli, ["stream", uri, "--record", root,
                                    "--label", "golden"])
        if code != 0:
            print(f"FAIL  exit {code}\n{err}")
            return 1
        own = [r for r in rows if r.get("type") not in ("frame", "values")]
        folder = the_folder(root)
        if not folder.name.endswith(" golden"):
            print(f"FAIL  the folder's name {folder.name!r} has no label")
            return 1
        started = [r for r in own if r.get("type") == "recording"]
        if not started or Path(started[0]["folder"]).name != folder.name:
            print("FAIL  the recording line doesn't name the folder")
            return 1
        if rewrite:
            Path(golden_lines).write_text(golden.golden_text(own, IGNORED),
                                          encoding="utf-8", newline="\n")
            recording_compare.update(folder, golden_folder)
            print(f"ok    rewrote {golden_lines} and {golden_folder}")
            return 0
        expected = golden.parse(Path(golden_lines).read_text(encoding="utf-8"),
                                golden_lines)
        problems = golden.compare(own, expected, IGNORED)
        if golden.report(problems, golden_lines):
            return 1
        found = recording_compare.compare(
            folder, golden_folder, frames_from=Path(fixture) / "frames.csv")
        for f in found:
            print(f"FAIL  {f}")
        if found:
            print(f"      (rewrite it from this run with --update: {golden_folder})")
            return 1
        print(f"ok    the folder matches {golden_folder}")
        return 0


def marks(cli):
    typed = "lap 1\n\nsecond lap\r\n\xf8l".encode("utf-8")
    with tempfile.TemporaryDirectory(prefix="havne-cli-marks-") as root:
        code, rows, err = run(cli, ["stream", "mock://marks", "--count", "30",
                                    "--record", root], typed)
        if code != 0:
            print(f"FAIL  exit {code}\n{err}")
            return 1
        want = ["lap 1", "", "second lap", "\xf8l"]
        got = [r["label"] for r in rows if r.get("type") == "mark"]
        if got != want:
            print(f"FAIL  mark lines {got!r}, want {want!r}")
            return 1
        text = (the_folder(root) / "markers.csv").read_bytes().decode("utf-8")
        labels = [line.split(",", 1)[1] for line in text.splitlines()[1:]]
        if labels != want:
            print(f"FAIL  markers.csv's labels {labels!r}, want {want!r}")
            return 1
        closed = [r for r in rows if r.get("type") == "recording"
                  and r.get("state") == "closed"]
        if closed != [{"type": "recording", "state": "closed", "whole": True}]:
            print(f"FAIL  the closing line {closed!r}")
            return 1
        end = json.dumps(rows[-1], separators=(",", ":"))
        events = (the_folder(root) / "events.log").read_bytes().decode("utf-8")
        if f"  note  {end}" not in events:
            print(f"FAIL  events.log has no note of the end line {end}")
            return 1
    print("ok    each line typed is a marker")
    return 0


def hang(cli, dll):
    """Windows: the fake DLL holds its disconnect 6 s, and Ctrl+Break
    comes after the first frame; the recorder closes while still
    attached, 2 s on, so its files end whole before the session's close
    returns"""
    import os
    import signal
    import threading
    env = dict(os.environ, ECUIO_FAKE_DISCONNECT_DELAY_MS="6000")
    with tempfile.TemporaryDirectory(prefix="havne-cli-hang-") as root:
        p = subprocess.Popen([cli, "stream", f"j2534://{dll}", "--record", root],
                             stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, env=env,
                             creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)
        # Both pipes read as they come, so the client's trace on stderr
        # never fills its pipe; the first frame says the session started,
        # after the handlers went in: a fixed sleep instead raced the
        # connect on a loaded machine
        out_lines, err_chunks = [], []
        first_frame = threading.Event()

        def read_out():
            for line in p.stdout:
                out_lines.append(line)
                if line.startswith(b'{"type":"frame"'):
                    first_frame.set()

        readers = [threading.Thread(target=read_out),
                   threading.Thread(target=lambda: err_chunks.extend(p.stderr))]
        for r in readers:
            r.start()

        def ended():
            for r in readers:
                r.join()
            return b"".join(out_lines), b"".join(err_chunks)

        if not first_frame.wait(30):
            p.kill()
            p.wait()
            out, err = ended()
            print(f"FAIL  no frame in 30 s\n{out.decode()[-400:]}\n{err.decode()[-400:]}")
            return 1
        try:
            p.send_signal(signal.CTRL_BREAK_EVENT)
        except OSError as e:
            p.kill()
            p.wait()
            ended()
            print(f"skip  no console to send Ctrl+Break through: {e}")
            return SKIP
        try:
            p.wait(timeout=20)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            ended()
            print("FAIL  still running 20 s after Ctrl+Break")
            return 1
        out, err = ended()
        rows = golden.parse(out.decode("utf-8"), "stdout")
        own = [r for r in rows if r.get("type") not in ("frame", "values")]
        types = [(r.get("type"), r.get("state")) for r in own]
        if p.returncode != 0 or not own or own[-1].get("reason") != "interrupted":
            print(f"FAIL  exit {p.returncode}, lines {types}\n{err.decode()}")
            return 1
        if ("recording", "closed") not in types:
            print(f"FAIL  no closing recording line: {types}")
            return 1
        events = (the_folder(root) / "events.log").read_bytes().decode("utf-8")
        if "  end  interrupted: the session's close didn't finish: " not in events:
            print(f"FAIL  events.log's summary:\n{events[-400:]}")
            return 1
    print("ok    an interrupted close that hangs still ends the recording whole")
    return 0


SKIP = 77


def main():
    command, cli = sys.argv[1], sys.argv[2]
    if command == "hang":
        return hang(cli, sys.argv[3])
    if command == "replay":
        return replay(cli, sys.argv[3], sys.argv[4], sys.argv[5],
                      "--update" in sys.argv[6:])
    if command == "marks":
        return marks(cli)
    print(f"cli_record: no command {command!r}", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
