"""havne-cli triage against the simulated ECU over an ELM327 (ADR-0080): an
engine ECU left part-written (flash=boot) answers only its tester present
and is called likely in its bootloader; the whole car answers its reads;
the shared text holds no VIN."""
import json
import subprocess
import sys

sys.dont_write_bytecode = True
from cli_kit import Emulator  # noqa: E402

TIMEOUT_S = 180


def run(cli, sim_uri, *args):
    sim = Emulator(cli, sim_uri, TIMEOUT_S)
    try:
        p = subprocess.run(
            [cli, "triage", f"elm327://127.0.0.1:{sim.port}", *args],
            capture_output=True, timeout=TIMEOUT_S)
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
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
