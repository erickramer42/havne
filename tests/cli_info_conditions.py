import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

def run(cli, *args):
    r = subprocess.run([cli, "info", *args], capture_output=True, timeout=60)
    lines = [json.loads(l) for l in r.stdout.decode().splitlines() if l.strip()]
    return r, lines

def main():
    cli, folder, sets = (os.path.abspath(a) for a in sys.argv[1:4])
    judged = os.path.join(sets, "replay.json")
    ok = True

    def check(what, cond, shown):
        nonlocal ok
        if not cond:
            print(f"FAIL  {what}: {shown}")
            ok = False

    r, lines = run(cli, folder, "--conditions", judged, "--profile", "obd2")
    events = [l for l in lines if l.get("type") == "evaluated"]
    total = [l for l in lines if l.get("type") == "evaluation"]
    kinds = [l.get("type") for l in lines]
    check("a judged recording", r.returncode == 0 and len(total) == 1, (r.returncode, total))
    if total:
        t = total[0]
        check("its counts", (t["decoded"], t["status"], t["events"], t["fired"]) ==
              ("obd2", "success", len(events), sum(1 for e in events if e["fired"]))
              and t["rows"] == 7074 and "why" not in t, t)
        check("its place", kinds[-2:] == ["evaluation", "summary"], kinds[-4:])
    check("its events", len(events) == 91 and
          {e["key"] for e in events} == {"running", "turning", "rpm_fresh"} and
          sum(1 for e in events if e["fired"]) == 5, len(events))
    if events:
        first = events[0]
        check("an event's fields", sorted(first) == [
            "fired", "key", "stale", "state", "t_us", "term", "type", "value"] and
            (first["t_us"], first["key"], first["state"], first["fired"], first["stale"]) ==
            (416842, "running", "off", False, False), first)
        times = [e["t_us"] for e in events]
        check("in time order", times == sorted(times), times[:5])

    r, lines = run(cli, folder, "--conditions", judged)
    total = [l for l in lines if l.get("type") == "evaluation"]
    check("no profile named", r.returncode == 0 and len(total) == 1 and
          (total[0]["decoded"], total[0]["events"], total[0]["rows"]) == (None, 0, 0) and
          "--profile" in total[0].get("why", "") and
          not [l for l in lines if l.get("type") == "evaluated"], (r.returncode, total))

    r, lines = run(cli, folder, "--conditions", judged, "--profile", "no-such")
    total = [l for l in lines if l.get("type") == "evaluation"]
    check("an unknown profile", r.returncode == 0 and len(total) == 1 and
          total[0]["decoded"] is None and total[0].get("why"), (r.returncode, total))

    r, lines = run(cli, folder, "--conditions", os.path.join(sets, "refused.json"))
    kinds = [l.get("type") for l in lines]
    check("a refused file", r.returncode == 3 and "error" in kinds and
          "evaluation" not in kinds and "recording" not in kinds, (r.returncode, kinds))

    r, lines = run(cli, folder)
    check("without --conditions", r.returncode == 0 and
          not [l for l in lines if l.get("type") in ("evaluated", "evaluation")], r.returncode)
    with tempfile.TemporaryDirectory() as tmp:
        own = os.path.join(tmp, "rec")
        shutil.copytree(folder, own)
        copy = os.path.join(sets, "..", "signals", "extras.json")
        shutil.copyfile(copy, os.path.join(own, "signals.json"))
        with open(copy, "rb") as f:
            sha = hashlib.sha256(f.read()).hexdigest()
        with open(os.path.join(own, "events.log"), "w", newline="\n") as f:
            f.write("ecuio session recording, format 4 (ADR-0049)\n"
                    "started  2026-11-05 12:00:00.000 (local time)\n"
                    "utc  2026-11-05T18:00:00.000Z\ncore  0.9.0\nuri  mock://x\n"
                    "profile  obd2\nframe flags  complete\n"
                    f"signal file  signals.json,{sha}\n"
                    "columns  local time, seconds since the recording started\n\n")
        r, lines = run(cli, own, "--conditions", judged)
        total = [l for l in lines if l.get("type") == "evaluation"]
        check("its own signal file", len(total) == 1 and
              total[0]["decoded"] == "signals.json" and total[0]["status"] == "success",
              (r.returncode, total))
        with open(os.path.join(own, "signals.json"), "a") as f:
            f.write(" ")
        r, lines = run(cli, own, "--conditions", judged)
        total = [l for l in lines if l.get("type") == "evaluation"]
        check("a changed signal file is not taken", len(total) == 1 and
              total[0]["decoded"] != "signals.json", (r.returncode, total))

    r, _ = run(cli, folder, "--profile", "obd2")
    check("--profile alone", r.returncode == 2 and
          b"--profile goes with --conditions" in r.stderr, (r.returncode, r.stderr))
    if ok:
        print("ok")
    return 0 if ok else 1

if __name__ == "__main__":
    sys.exit(main())
