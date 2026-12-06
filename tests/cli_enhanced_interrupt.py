# File/layer: tests/cli_enhanced_interrupt.py | test-only, Python 3.8+, no packages
# Testing: HARNESS (ctest CliSignalTest.EnhancedCodesEndsAtAnInterrupt):
#          havne-cli enhanced-codes ends at an interrupt with the
#          interrupted end line and reads no module after it
#
#   <python> cli_enhanced_interrupt.py <havne-cli>
#
# The run is held before its first module's read
# (HAVNE_CLI_EXPORT_HOLD_MS, which says so on stderr) and gets Ctrl+Break (a
# process group of its own on Windows) or SIGINT there. It must exit 1, end
# with {"type":"end","reason":"interrupted"} and carry no module's line.
# Exit 77 where this process has no console to send the event through.

import json
import os
import signal
import subprocess
import sys
import threading

SKIP = 77
HOLD_MS = 20000
HELD_WAIT_S = 30


def main():
    cli = sys.argv[1]
    env = dict(os.environ)
    env["HAVNE_CLI_EXPORT_HOLD_MS"] = str(HOLD_MS)
    kw = {"stdout": subprocess.PIPE, "stderr": subprocess.PIPE,
          "stdin": subprocess.DEVNULL, "env": env}
    if os.name == "nt":
        kw["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
    p = subprocess.Popen([cli, "enhanced-codes", "mock://golden"], **kw)
    held = []
    reader = threading.Thread(target=lambda: held.append(p.stderr.readline()))
    reader.start()
    reader.join(HELD_WAIT_S)
    if reader.is_alive() or not held or \
            not held[0].startswith(b"havne-cli: holding the enhanced-codes's"):
        p.kill()
        out, err = p.communicate()
        reader.join()
        print(f"FAIL  didn't hold within {HELD_WAIT_S} s: exit {p.returncode}, "
              f"{(held[0] if held else b'') + err!r}")
        return 1
    try:
        p.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt"
                      else signal.SIGINT)
    except OSError as e:
        p.kill()
        p.communicate()
        print(f"skip  no console to send the interrupt through: {e}")
        return SKIP
    try:
        out, err = p.communicate(timeout=HOLD_MS / 2000)
    except subprocess.TimeoutExpired:
        p.kill()
        p.communicate()
        print(f"FAIL  still running {HOLD_MS / 2000:.0f} s after the interrupt")
        return 1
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
