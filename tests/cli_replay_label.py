import os
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
from cli_kit import of_type, run  # noqa: E402

NAME = "O2 S1 Voltage"
LABEL = "O2 B1S1 Voltage"


def main():
    cli = sys.argv[1]
    code, rows, err = run(cli, ["stream", "mock://x?profile=obd2", "--values", "--count", "1"],
                          timeout=60)
    signals = of_type(rows, "signals")
    found = [s for s in signals[0]["signals"] if s["name"] == NAME] if signals else []
    if code != 0 or not found:
        print(f"FAIL  the signals line: exit {code} {err!r}")
        return 1
    key, ident = found[0]["key"], found[0]["id"]
    with tempfile.TemporaryDirectory(prefix="havne-cli-replay-label-") as root:
        frames = "host_us,timestamp_us,id,flags,data\n"
        for i in range(4):
            t = 100000 * i
            frames += f"{t},{t},0x7E8,0x0,41 0C 1F 40\n"
        Path(root, "frames.csv").write_text(frames, "utf-8", newline="\n")
        Path(root, "events.log").write_text(
            "ecuio session recording, format 4\n\n"
            "10:00:00.000  +0.000  note  start\n"
            f"10:00:00.150  +0.150  named  {key}  {LABEL}\n", "utf-8", newline="\n")
        uri = "replay://" + os.path.join(root, "frames.csv").replace("\\", "/")
        code, rows, err = run(cli, ["stream", uri + "?profile=obd2&speed=max", "--values"],
                              timeout=60)
    labels = of_type(rows, "label")
    want = {"type": "label", "id": ident, "key": key, "label": LABEL}
    if code != 0 or len(labels) != 1:
        print(f"FAIL  {len(labels)} label lines, exit {code} {err!r}")
        return 1
    got = {k: v for k, v in labels[0].items() if k != "t_us"}
    if got != want or not isinstance(labels[0].get("t_us"), int):
        print(f"FAIL  label line {labels[0]} unlike {want} with a t_us")
        return 1
    return 0


sys.exit(main())
