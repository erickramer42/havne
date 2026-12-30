
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

from cli_kit import Emulator, run_modes

SIM_VIN = "ZZZFAKE11M0000001"

def run(cli, args, want=0):
    started = time.monotonic()
    done = subprocess.run([cli] + args, capture_output=True,
                          env=dict(os.environ, HAVNE_CLI_HEALTH_QUIET_MS="200"))
    took = time.monotonic() - started
    out = done.stdout.decode("utf-8")
    lines = [json.loads(l) for l in out.splitlines()]
    if done.returncode != want:
        raise SystemExit(f"FAIL  {' '.join(args)} exited {done.returncode}, "
                         f"not {want}: {lines} {done.stderr.decode()}")
    return lines, out, took

def one(lines, kind):
    found = [l for l in lines if l["type"] == kind]
    if len(found) != 1:
        raise SystemExit(f"FAIL  {len(found)} {kind} lines in {lines}")
    return found[0]

def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()

def on_emulator(cli, sim_uri, uri, out, extra=()):
    emulator = Emulator(cli, sim_uri, seconds=100)
    try:
        return run(cli, ["health", uri.replace("PORT", str(emulator.port)), out,
                         "--format", "json"] + list(extra))
    finally:
        emulator.end()

def mock(cli):
    with tempfile.TemporaryDirectory() as d:
        txt = os.path.join(d, "mock.txt")
        lines, _, _ = run(cli, ["health", "mock://Daily driver", txt,
                                "--format", "text"])
        h = one(lines, "health")
        if h["source"] != "session" or not h["settled"] or h["ecus"] != 1 \
                or h["codes"] == 0 or h["vin_decoded"]:
            raise SystemExit(f"FAIL  the mock's health line {h}")
        report = read(txt)
        if "mock://<label>" not in report or "Daily" in report:
            raise SystemExit(f"FAIL  the mock's report reads {report}")
        lines, _, _ = run(cli, ["health", "mock://Daily driver", txt,
                                "--format", "text"], want=3)
        if one(lines, "error")["detail"] != "the file exists already" or \
                any(l["type"] == "session" for l in lines):
            raise SystemExit(f"FAIL  a second report wrote {lines}")
        lines, _, _ = run(cli, ["health", "mock://Daily driver",
                                os.path.join(d, "no-such-folder", "x.txt"),
                                "--format", "text"], want=3)
        if one(lines, "error")["detail"] != "the report's folder isn't there" \
                or any(l["type"] == "session" for l in lines):
            raise SystemExit(f"FAIL  a report into no folder began {lines}")

        uds = os.path.join(d, "uds.json")
        lines, _, took = run(cli, [
            "health", "mock://x?profile=uds-generic&did=7E8:F190&diagnose=0",
            uds, "--format", "json", "--seconds", "60"])
        if not one(lines, "health")["settled"] or took > 20:
            raise SystemExit(f"FAIL  the unasked reports took {took:.1f} s: "
                             f"{lines}")
        ecu = json.loads(read(uds))["ecus"][0]
        if ecu["state"] != "not asked":
            raise SystemExit(f"FAIL  the unasked ECU reads {ecu}")

    return 0

def simulated_car(cli):
    with tempfile.TemporaryDirectory() as d:
        car = os.path.join(d, "car.json")
        lines, out, took = on_emulator(
            cli, "mock://sim?values=canned",
            "elm327://127.0.0.1:PORT?profile=obd2", car)
        h = one(lines, "health")
        report = read(car)
        if SIM_VIN in report or SIM_VIN in out:
            raise SystemExit("FAIL  the VIN is in the report or its lines")
        v = json.loads(report)
        if not h["vin_decoded"] or not h["settled"] or h["values"] == 0 \
                or h["since_cleared"] != 5 or took > 30:
            raise SystemExit(f"FAIL  the car's health line {h} in {took:.1f} s")
        if not v["vehicle"]["vin_read"] or not v["key_values"] or \
                v["source"]["uri"] != "elm327://<address>?profile=obd2":
            raise SystemExit(f"FAIL  the car's report {v}")

    return 0

def slow_car(cli):
    with tempfile.TemporaryDirectory() as d:
        slow = os.path.join(d, "slow.json")
        lines, _, slow_took = on_emulator(
            cli, "mock://sim?values=canned&faults=late:3",
            "elm327://127.0.0.1:PORT?profile=obd2", slow, ["--seconds", "60"])
        h_slow = one(lines, "health")
        if (h_slow["since_cleared"] != 5 or not h_slow["settled"]
                or slow_took > 60):
            raise SystemExit(f"FAIL  the slow car's health line {h_slow} in "
                             f"{slow_took:.1f} s")

    return 0

def late_car(cli):
    with tempfile.TemporaryDirectory() as d:
        late = os.path.join(d, "late.json")
        lines, _, late_took = on_emulator(
            cli, "mock://sim?faults=late:1",
            "elm327://127.0.0.1:PORT?profile=uds-generic&did=7E8:F190", late)
        items = [i for e in json.loads(read(late))["ecus"]
                 for i in e["identification"]]
        if not one(lines, "health")["settled"] or not items or \
                any(i["outcome"] == "unasked" for i in items):
            raise SystemExit(f"FAIL  a late car's report in {late_took:.1f} "
                             f"s: {items}")
    return 0

def recording(cli, values_only):
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "rec.json")
        lines, _, _ = run(cli, ["health", values_only, out, "--format", "json"])
        h = one(lines, "health")
        v = json.loads(read(out))
        if h["source"] != "recording" or h["ecus"] != 0 or h["values"] == 0 \
                or v["ecus_note"] != "the recording has no frames" or \
                v["source"]["kind"] != "recording":
            raise SystemExit(f"FAIL  the recording's report {h} {v}")
        past = os.path.join(d, "past.json")
        lines, _, _ = run(cli, ["health", values_only, past, "--format",
                                "json", "--from", "100000"], want=3)
        detail = one(lines, "error")["detail"]
        if not detail.startswith("the range starts at 100000 s, after the "
                                 "recording ends at ") or os.path.exists(past):
            raise SystemExit(f"FAIL  a range past the end: {lines}")
        named = os.path.join(d, "20261101-090000 Daily driver")
        os.makedirs(named)
        shutil.copy(os.path.join(values_only, "events.log"), named)
        gone = os.path.join(d, "gone")
        for n, (base, word) in enumerate(((values_only, "read"),
                                          (named, "read"),
                                          (gone, "unread"))):
            out = os.path.join(d, f"base-{n}.json")
            lines, stdout, _ = run(cli, ["health", values_only, out, "--format",
                                         "json", "--baseline", base])
            h = one(lines, "health")
            text = read(out)
            b = json.loads(text)["baseline"]
            ok = h["baseline"] == word and "Daily" not in text + stdout
            if word == "read":
                ok = ok and b["read"] and b["is_source"] and \
                    b["started"] == "2026-11-03T04:10:27Z" and \
                    b["profile"] == "obd2" and b["backend"] == "replay"
            else:
                ok = ok and not b["read"] and \
                    b["why"] == "its folder is gone: it was moved or deleted"
            if not ok:
                raise SystemExit(f"FAIL  --baseline {base}: {h} {b}")
    print(f"ok    a recording of values alone ({h['values']} values), a "
          "range past its end, and its baseline read, copied and gone")
    return 0

if __name__ == "__main__":
    modes = {f.__name__: (lambda f=f: f(sys.argv[1])) for f in (mock, simulated_car, slow_car, late_car)}
    modes["recording"] = lambda: recording(*sys.argv[1:3])
    sys.exit(run_modes(modes, ",".join(modes), 5))
