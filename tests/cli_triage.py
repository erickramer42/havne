"""havne-cli triage against the simulated ECU over an ELM327 (ADR-0080): an
engine ECU left part-written (flash=boot) answers only its tester present
and is called likely in its bootloader; the whole car answers its reads;
the shared text holds no VIN; a plugin's expected module the car lacks is
named as a gap."""
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True
from cli_kit import Emulator  # noqa: E402

TIMEOUT_S = 180
MODULE_WAIT_S = 15


EXPECTING_PLUGIN = {
    "havne_plugin": 1, "id": "gaps", "name": "Gaps", "version": "1.0.0",
    "requires": {"core": "0.10.0"}, "source": {"name": "t"},
    "tiers": ["data"],
    "ecus": [{"id": "pcm", "rx": "7E8"}, {"id": "ghost", "rx": "7EA"}],
    "expected": ["pcm", "ghost"],
    "variants": [{"id": "base", "files": ["a.json"]}],
    "files": {"a.json": {
        "havne_signals": 1, "extends": "obd2",
        "signals": [{"key": "ghost_did", "name": "Ghost", "ecu": "ghost",
                     "read": {"service": "22", "number": "F40D"},
                     "field": {"byte": 0}}]}}}


NO_JOURNAL = ("havne-cli: no flash journal was checked: the settings "
              "folder has no backups folder")


def this_core(cli):
    p = subprocess.run([cli, "--version"], capture_output=True,
                       timeout=TIMEOUT_S)
    return p.stdout.decode("utf-8").split()[1].split("-")[0]


def run(cli, sim_uri, *args, uri="", env=None):
    sim = Emulator(cli, sim_uri, TIMEOUT_S)
    try:
        p = subprocess.run(
            [cli, "triage", f"elm327://127.0.0.1:{sim.port}{uri}", *args],
            capture_output=True, timeout=TIMEOUT_S, env=env)
    finally:
        sim.end()
    return p.returncode, p.stdout.decode("utf-8"), p.stderr.decode("utf-8")


def engine_of(out):
    rows = [json.loads(l) for l in out.splitlines()]
    return {r["rx"]: r for r in rows if r["type"] == "triage"}.get("0x7E8", {})


def main():
    cli = sys.argv[1]
    failed = 0
    code, out, err = run(cli, "mock://sim?flash=boot", "--timeout", "5")
    engine = engine_of(out)
    if code != 0 or engine.get("state") != "bootloader" or \
            "answers tester present (7E 00)" not in engine.get("reasons", []):
        print(f"FAIL  boot: exit {code}, {out}, {err}")
        failed += 1
    else:
        print(f"ok    boot: {engine['verdict']}")

    code, out, err = run(cli, "mock://sim", "--timeout", "5")
    engine = engine_of(out)
    if code != 0 or engine.get("state") != "answering":
        print(f"FAIL  whole: exit {code}, {out}, {err}")
        failed += 1
    else:
        print("ok    whole: answering")

    code, out, err = run(cli, "mock://sim", "--timeout", "5", "--text")
    if code != 0 or "Module 0x7E8: answers its reads" not in out or \
            "VIN" in out or '{"type"' in out:
        print(f"FAIL  text: exit {code}, {out!r}, {err}")
        failed += 1
    else:
        print("ok    text: no VIN")
    core = this_core(cli)
    if tuple(map(int, core.split("."))) < (0, 10, 0):
        EXPECTING_PLUGIN["requires"]["core"] = core
    with tempfile.TemporaryDirectory() as tmp:
        pkg = Path(tmp) / "gaps.havne-plugin.json"
        pkg.write_text(json.dumps(EXPECTING_PLUGIN), "utf-8")
        uri = "?profile=plugin.gaps.base"
        code, out, err = run(cli, "mock://sim", "--plugin", str(pkg),
                             "--timeout", "5", uri=uri)
        gaps = [json.loads(l) for l in out.splitlines()
                if '"triage_gap"' in l]
        if code != 0 or [g["words"] for g in gaps] != \
                ["expected at 0x7EA, silent"]:
            print(f"FAIL  gap: exit {code}, {out}, {err}")
            failed += 1
        else:
            print(f"ok    gap: {gaps[0]['words']}")
        code, out, err = run(cli, "mock://sim", "--plugin", str(pkg),
                             "--timeout", "5", "--text", uri=uri)
        if code != 0 or "Module ghost: expected at 0x7EA, silent" not in out:
            print(f"FAIL  gap text: exit {code}, {out!r}, {err}")
            failed += 1
        else:
            print("ok    gap text")
        code, out, err = run(cli, "mock://sim", "--plugin", str(pkg),
                             "--timeout", "5")
        sessions = [json.loads(l) for l in out.splitlines()
                    if '"type":"session"' in l]
        if code != 0 or [s["profile"] for s in sessions] != \
                ["plugin.gaps.base"] or '"triage_gap"' not in out:
            print(f"FAIL  one variant, no profile=: exit {code}, {out}, {err}")
            failed += 1
        else:
            print("ok    one variant, no profile=: the plugin's set opens")
        declaring = json.loads(json.dumps(EXPECTING_PLUGIN))
        declaring["havne_plugin"] = 3
        declaring["ecus"][0]["session"] = "extended"
        declaring["publisher"] = {"name": "n", "contact": "c",
                                  "license": "MIT", "terms": "t"}
        pkg.write_text(json.dumps(declaring), "utf-8")
        settings = Path(tmp) / "settings"
        settings.mkdir()
        code, out, err = run(cli, "mock://sim", "--plugin", str(pkg),
                             "--timeout", "5", uri=uri,
                             env=dict(os.environ,
                                      HAVNE_SETTINGS_DIR=str(settings)))
        engine = engine_of(out)
        live = "havne-cli: module ghost: expected at 0x7EA, silent"
        if code != 0 or err.splitlines() != [NO_JOURNAL, live] or \
                engine.get("state") != "answering" or engine.get("reasons"):
            print(f"FAIL  declared session: exit {code}, {out}, {err}")
            failed += 1
        else:
            print("ok    declared session: no consent applied, default session")
        format4 = json.loads(json.dumps(EXPECTING_PLUGIN))
        format4["havne_plugin"] = 4
        del format4["tiers"]
        format4["protocol"] = "uds"
        format4["target"] = "pcm"
        pkg.write_text(json.dumps(format4), "utf-8")
        code, out, err = run(cli, "mock://sim", "--plugin", str(pkg),
                             "--timeout", "5", "--text", uri=uri)
        if code != 0 or "Module ghost: expected at 0x7EA, silent" not in out:
            print(f"FAIL  format 4 gap: exit {code}, {out!r}, {err}")
            failed += 1
        else:
            print("ok    format 4 gap")
        pkg.write_text(json.dumps(EXPECTING_PLUGIN), "utf-8")
        began = time.monotonic()
        p = subprocess.run(
            [cli, "triage", "mock://x?profile=plugin.gaps.base", "--plugin",
             str(pkg), "--timeout", str(MODULE_WAIT_S)],
            capture_output=True, timeout=TIMEOUT_S)
        took = time.monotonic() - began
        said = "module ghost: expected at 0x7EA, not asked"
        if p.returncode != 0 or took >= 2 * MODULE_WAIT_S or \
                said not in p.stderr.decode("utf-8"):
            print(f"FAIL  mock reads no ghost: exit {p.returncode}, "
                  f"{took:.1f} s, {p.stderr!r}")
            failed += 1
        else:
            print("ok    mock reads no ghost: named, no wait")
    for label, args, want in (
            ("bad timeout", ["mock://demo", "--timeout", "0"], 2),
            ("unknown option", ["mock://demo", "--nope"], 2),
            ("second uri", ["mock://demo", "mock://demo"], 2),
            ("no uri", ["--text"], 2),
            ("no adapter", ["elm327://127.0.0.1:1", "--timeout", "2"], 3)):
        p = subprocess.run([cli, "triage", *args], capture_output=True,
                           timeout=TIMEOUT_S)
        if p.returncode != want:
            print(f"FAIL  {label}: exit {p.returncode}, want {want}")
            failed += 1
        else:
            print(f"ok    {label}: exit {want}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
