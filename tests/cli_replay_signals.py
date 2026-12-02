# File/layer: tests/cli_replay_signals.py | test-only, Python 3.8+
# Testing: HARNESS (ctest CliReplayTest.AReplayReadsWithItsOwnSignalFile):
#          havne-cli stream replay:// with no --signals decodes with the
#          recording's own signals.json (ADR-0051 section 4)
#
#   python tests/cli_replay_signals.py <havne-cli> <replay fixture> <signal file>
#
# A stretch of the replay fixture is streamed with --signals and
# --record. Its recording, replayed with no --signals and no profile=,
# must select the file's profile and give the same values lines; with its
# own name (rec.<16 hex>) the same again; with profile=obd2 the copy is
# unused; another .csv in the folder is a frames file of its own, which
# doesn't take the copy (raw); a malformed query is refused as core
# refuses it, the copy there or not; a copy past a written file's
# megabyte (a session's whole set, ADR-0065 section 3) still decodes its
# recording, in a replay and in view --frames, while the same bytes given
# as --signals are refused; and once signals.json no longer matches its
# hash the replay decodes nothing (raw) and stderr says why.

import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True  # no __pycache__ beside the tests
from cli_kit import of_type  # noqa: E402


def run(args):
    r = subprocess.run(args, capture_output=True, timeout=60)
    lines = [json.loads(l) for l in r.stdout.decode().splitlines() if l.strip()]
    return r, lines


def values(lines):
    return [l["values"] for l in of_type(lines, "values")]


def profile(lines):
    session = of_type(lines, "session")
    return session[0].get("profile") if session else None


def main():
    cli, fixture, signals = sys.argv[1], sys.argv[2], sys.argv[3]
    ok = True
    root = tempfile.mkdtemp(prefix="havne-cli-replay-signals-")
    try:
        r, made = run([cli, "stream", fixture + "?speed=max&from=100&to=102",
                       "--signals", signals, "--values", "--record", root])
        folders = os.listdir(root)
        if r.returncode != 0 or len(folders) != 1:
            print(f"FAIL  the recording: exit {r.returncode}, "
                  f"{len(folders)} folders, {r.stderr.decode(errors='replace')}")
            return 1
        folder = os.path.join(root, folders[0]).replace("\\", "/")
        recorded = profile(made)
        want = values(made)
        if not want:
            print("FAIL  the recording run gave no values lines")
            return 1

        # No profile=: the recorded one, the copy's values
        r, lines = run([cli, "stream", f"replay://{folder}?speed=max",
                        "--values"])
        if r.returncode != 0 or profile(lines) != recorded:
            print(f"FAIL  no profile=: exit {r.returncode}, profile "
                  f"{profile(lines)}, want {recorded}: "
                  f"{r.stderr.decode(errors='replace')}")
            ok = False
        elif values(lines) != want:
            print(f"FAIL  no profile=: {len(values(lines))} values lines "
                  f"unlike the recording run's {len(want)}")
            ok = False

        # Its own name
        with open(os.path.join(folder, "signals.json"), "rb") as f:
            own = "rec." + hashlib.sha256(f.read()).hexdigest()[:16]
        r, lines = run([cli, "stream",
                        f"replay://{folder}?speed=max&profile={own}",
                        "--values"])
        if r.returncode != 0 or profile(lines) != own or values(lines) != want:
            print(f"FAIL  profile={own}: exit {r.returncode}, profile "
                  f"{profile(lines)}, {len(values(lines))} values lines")
            ok = False

        # Another profile: the copy is unused
        r, lines = run([cli, "stream",
                        f"replay://{folder}?speed=max&profile=obd2",
                        "--values", "--count", "5"])
        if r.returncode != 0 or profile(lines) != "obd2" or r.stderr:
            print(f"FAIL  profile=obd2: exit {r.returncode}, profile "
                  f"{profile(lines)}, stderr {r.stderr!r}")
            ok = False

        # Another .csv beside it: its own frames, so not the folder's copy
        shutil.copy(os.path.join(folder, "frames.csv"), os.path.join(folder, "other.csv"))
        r, lines = run([cli, "stream", f"replay://{folder}/other.csv?speed=max",
                        "--values", "--count", "5"])
        if r.returncode != 0 or profile(lines) != "raw":
            print(f"FAIL  other.csv: exit {r.returncode}, profile {profile(lines)}")
            ok = False

        # A query core refuses stays refused with the copy there
        for query in ["?", "?speed=max&&loop=0"]:
            r, lines = run([cli, "stream", f"replay://{folder}{query}", "--values"])
            if r.returncode != 3:
                print(f"FAIL  {query!r}: exit {r.returncode}, profile {profile(lines)}")
                ok = False

        # A copy past a written file's megabyte: read as the recording's,
        # refused as a file a user gives
        big = folder + "-big"
        shutil.copytree(folder, big)
        with open(os.path.join(big, "signals.json"), "rb") as f:
            body = f.read().rstrip()
        padded = body[:-1] + b" " * (1024 * 1024 + 64 - len(body)) + b"}"
        with open(os.path.join(big, "signals.json"), "wb") as f:
            f.write(padded)
        with open(os.path.join(big, "events.log"), "rb") as f:
            events = f.read()
        was = hashlib.sha256(open(os.path.join(folder, "signals.json"),
                                  "rb").read()).hexdigest().encode()
        if not body.endswith(b"}") or was not in events:
            print("FAIL  the recording's copy or its hash line isn't as expected")
            ok = False
        with open(os.path.join(big, "events.log"), "wb") as f:
            f.write(events.replace(was, hashlib.sha256(padded).hexdigest().encode()))
        r, lines = run([cli, "stream", f"replay://{big}?speed=max", "--values"])
        if r.returncode != 0 or profile(lines) != recorded or values(lines) != want:
            print(f"FAIL  a copy of {len(padded)} bytes: exit {r.returncode}, "
                  f"profile {profile(lines)}, {len(values(lines))} values lines: "
                  f"{r.stderr.decode(errors='replace')}")
            ok = False
        r, lines = run([cli, "view", big, "--frames"])
        viewed = of_type(lines, "opened")
        if (r.returncode != 0 or not viewed
                or viewed[0].get("frames") != "signals.json"):
            print(f"FAIL  view --frames over the large copy: exit {r.returncode}, "
                  f"{viewed[:1]}: {r.stderr.decode(errors='replace')}")
            ok = False
        r, lines = run([cli, "stream", fixture + "?speed=max&from=100&to=102",
                        "--signals", os.path.join(big, "signals.json"),
                        "--values"])
        if r.returncode != 3 or values(lines):
            print(f"FAIL  the large copy as --signals: exit {r.returncode}, "
                  f"{len(values(lines))} values lines; a written file is "
                  "held to its megabyte")
            ok = False

        # A file a user gives is held to a written file's signals too,
        # however few its bytes
        many = os.path.join(root, "many.json")
        with open(many, "w", encoding="utf-8") as f:
            json.dump({
                "havne_signals": 1, "name": "Many", "source": {"name": "t"},
                "ecus": [{"id": "a", "rx": "7E8"}, {"id": "b", "rx": "7E9"}],
                "signals": [{"key": f"s{i}", "name": f"S{i}",
                             "ecu": "ab"[i // 1024],
                             "read": {"service": "22",
                                      "number": f"{0x1000 + i % 1024:04X}"},
                             "field": {"byte": 0}} for i in range(1025)]}, f)
        r, lines = run([cli, "stream", fixture + "?speed=max&from=100&to=102",
                        "--signals", many, "--values"])
        said = r.stdout.decode(errors="replace") + r.stderr.decode(errors="replace")
        if r.returncode != 3 or "lists 1025, more than 1024" not in said:
            print(f"FAIL  1025 signals as --signals: exit {r.returncode}, "
                  f"{said[:300]!r}")
            ok = False

        # A copy changed since: raw, and stderr says why
        with open(os.path.join(folder, "signals.json"), "ab") as f:
            f.write(b" ")
        r, lines = run([cli, "stream", f"replay://{folder}?speed=max",
                        "--values"])
        err = r.stderr.decode(errors="replace")
        if (r.returncode != 0 or profile(lines) != "raw" or values(lines)
                or "doesn't match its hash" not in err):
            print(f"FAIL  a changed copy: exit {r.returncode}, profile "
                  f"{profile(lines)}, {len(values(lines))} values lines, "
                  f"stderr {err!r}")
            ok = False
    finally:
        shutil.rmtree(root, ignore_errors=True)
    if ok:
        print(f"ok    {len(want)} values lines replayed through the copy "
              f"({recorded}), its own name, unused under obd2 and for another "
              ".csv, a bad query refused, a copy past a megabyte read, "
              "refused once changed")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
