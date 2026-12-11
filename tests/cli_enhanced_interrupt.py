import json
import sys

sys.dont_write_bytecode = True
from cli_kit import held_at, send_interrupt, spawn  # noqa: E402

SKIP = 77
HOLD_MS = 20000
HELD_WAIT_S = 30


def main():
    cli = sys.argv[1]
    p = spawn([cli, "enhanced-codes", "mock://golden"],
              HAVNE_CLI_EXPORT_HOLD_MS=str(HOLD_MS))
    said = held_at(p, b"havne-cli: holding the enhanced-codes's", HELD_WAIT_S)
    if said is not None:
        print(f"FAIL  didn't hold within {HELD_WAIT_S} s: exit {p.returncode}, "
              f"{said!r}")
        return 1
    got = send_interrupt(p, HOLD_MS / 2000)
    if got == "skip":
        return SKIP
    if isinstance(got, str):
        print(f"FAIL  {got}")
        return 1
    out, err, _ = got
    lines = [json.loads(l) for l in out.decode("utf-8").splitlines()]
    types = [l["type"] for l in lines]
    if p.returncode != 1 or types != ["start", "session", "end"] or \
            lines[-1] != {"type": "end", "reason": "interrupted"}:
        print(f"FAIL  exit {p.returncode}, lines {lines}, "
              f"{err.decode('utf-8', 'replace')}")
        return 1
    print(f"ok    enhanced-codes: exit 1, {lines[-1]}, no module read")
    return 0


if __name__ == "__main__":
    sys.exit(main())
