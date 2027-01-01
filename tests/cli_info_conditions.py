import hashlib
import shutil
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
from cli_kit import Fails, of_type, run, run_modes  # noqa: E402

FIXTURES = Path(__file__).resolve().parent / "fixtures"
REPLAY = FIXTURES / "replay" / "2026-10-25-engine-start"
SETS = FIXTURES / "conditions"
JUDGED = SETS / "replay.json"


def info(cli):
    fail = Fails()

    def judged(folder, *args):
        code, rows, _ = run(cli, ["info", folder, "--conditions", *args], timeout=60)
        total = of_type(rows, "evaluation")
        return code, rows, total[0] if len(total) == 1 else {}, of_type(rows, "evaluated")

    code, rows, t, events = judged(REPLAY, JUDGED, "--profile", "obd2")
    fired = sum(1 for e in events if e["fired"])
    if code != 0 or [r["type"] for r in rows[-2:]] != ["evaluation", "summary"] or "why" in t or \
            [t.get(k) for k in ("decoded", "status", "events", "fired", "rows")] != \
            ["obd2", "success", len(events), fired, 7074]:
        fail(f"a judged recording: exit {code} {t}")
    if (len(events), fired) != (91, 5) or {e["key"] for e in events} != {"running", "turning", "rpm_fresh"} or \
            [e["t_us"] for e in events] != sorted(e["t_us"] for e in events):
        fail(f"its events: {len(events)}, {fired} fired")
    elif set(events[0]) != {"fired", "key", "stale", "state", "t_us", "term", "type", "value"} or \
            [events[0][k] for k in ("t_us", "key", "state", "fired", "stale")] != \
            [416842, "running", "off", False, False]:
        fail(f"an event's fields: {events[0]}")

    code, _, t, events = judged(REPLAY, JUDGED)
    if code != 0 or events or [t.get(k) for k in ("decoded", "events", "rows")] != [None, 0, 0] or \
            "--profile" not in t.get("why", ""):
        fail(f"no profile named: exit {code} {t}")
    code, _, t, _ = judged(REPLAY, JUDGED, "--profile", "no-such")
    if code != 0 or t.get("decoded", 0) is not None or not t.get("why"):
        fail(f"an unknown profile: exit {code} {t}")
    code, rows, _, _ = judged(REPLAY, SETS / "refused.json")
    kinds = {r["type"] for r in rows}
    if code != 3 or "error" not in kinds or kinds & {"evaluation", "recording"}:
        fail(f"a refused file: exit {code} {kinds}")
    code, rows, _ = run(cli, ["info", REPLAY])
    if code != 0 or any(r["type"].startswith("evaluat") for r in rows):
        fail(f"without --conditions: exit {code}")
    code, _, err = run(cli, ["info", REPLAY, "--profile", "obd2"])
    if code != 2 or "--profile goes with --conditions" not in err:
        fail(f"--profile alone: exit {code} {err}")

    with tempfile.TemporaryDirectory() as tmp:
        own = Path(tmp, "rec")
        shutil.copytree(REPLAY, own)
        copy = (FIXTURES / "signals" / "extras.json").read_bytes()
        (own / "signals.json").write_bytes(copy)
        (own / "events.log").write_text(
            "ecuio session recording, format 4 (ADR-0049)\nstarted  2026-11-05 12:00:00.000 (local time)\n"
            "utc  2026-11-05T18:00:00.000Z\ncore  0.9.0\nuri  mock://x\nprofile  obd2\nframe flags  complete\n"
            f"signal file  signals.json,{hashlib.sha256(copy).hexdigest()}\n"
            "columns  local time, seconds since the recording started\n\n", "utf-8", newline="\n")
        _, _, t, _ = judged(own, JUDGED)
        if (t.get("decoded"), t.get("status")) != ("signals.json", "success"):
            fail(f"its own signal file: {t}")
        (own / "signals.json").write_bytes(copy + b" ")
        _, _, t, _ = judged(own, JUDGED)
        if t.get("decoded", "signals.json") == "signals.json":
            fail(f"a changed signal file is taken: {t}")
    return fail.bad


def refuse(folder):
    text = b'{"havne_conditions":1,"conditions":[{"key":"x"}]}\n'
    (folder / "conditions.json").write_bytes(text)
    log = (folder / "events.log").read_text("utf-8").split("\n")
    head = "conditions  conditions.json,"
    (folder / "events.log").write_text("\n".join(
        head + hashlib.sha256(text).hexdigest() if line.startswith(head) else line for line in log),
        "utf-8", newline="\n")


SPOILS = (
    (lambda d: (d / "conditions.json").write_bytes((d / "conditions.json").read_bytes() + b" "),
     "doesn't match its hash"),
    (lambda d: (d / "conditions.json").unlink(), "is missing"),
    (refuse, "doesn't load: line 1, column "),
    (lambda d: (d / "signals.csv").unlink(), "can't be checked: the recording doesn't open"),
)


def replayed(cli):
    fail = Fails()

    def stream(folder):
        return run(cli, ["stream", f"replay://{folder.as_posix()}?profile=obd2&speed=max"], timeout=30)

    fixture = FIXTURES / "recording" / "conditions"
    code, rows, _ = stream(fixture)
    if code != 0 or [r.get("source") for r in of_type(rows, "conditions")] != ["recording"]:
        fail(f"the fixture's own copy: exit {code}, {of_type(rows, 'conditions')}")
    for spoil, words in SPOILS:
        with tempfile.TemporaryDirectory(prefix="havne-cli-conditions-") as scratch:
            folder = Path(scratch, "copy")
            shutil.copytree(fixture, folder)
            spoil(folder)
            code, rows, err = stream(folder)
        end = rows[-1] if rows else {}
        if code != 0 or f"havne-cli: the recording's conditions.json {words}" not in err or \
                "; judging no conditions" not in err or {r["type"] for r in rows} & {"conditions", "condition"} or \
                (end.get("reason"), end.get("frames")) != ("replay-end", 217) or "conditions_dropped" in end:
            fail(f"{words}: exit {code}, end {end}, {err!r}")
    return fail.bad


if __name__ == "__main__":
    sys.exit(run_modes({"info": lambda: info(sys.argv[1]), "replayed": lambda: replayed(sys.argv[1])},
                       "info,replayed", 2))
