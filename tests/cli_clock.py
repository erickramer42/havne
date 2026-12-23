
import sys
import time

sys.dont_write_bytecode = True
from cli_kit import gave_up, run  # noqa: E402

ANCHOR = ("t0_utc_us", "t0_utc_within_us", "clock")
SLACK_US = 1000000


def clock_name():
    if sys.platform == "win32":
        return "QueryPerformanceCounter"
    if sys.platform == "darwin":
        return "CLOCK_MONOTONIC_RAW"
    return "CLOCK_BOOTTIME"


def start_of(rows):
    return rows[0] if rows and rows[0].get("type") == "start" else None


def live_case(cli):
    before = int(time.time() * 1e6)
    code, rows, err = run(cli, ["stream", "mock://", "--count", "1"])
    after = int(time.time() * 1e6)
    start = start_of(rows)
    if code != 0 or start is None or start.get("schema") != 1:
        return gave_up(f"a mock stream's start line: exit {code} {start!r} {err!r}")
    if start.get("clock") != clock_name():
        return gave_up(f"the clock's name: {start!r}, not {clock_name()}")
    t0 = start.get("t0_utc_us")
    if type(t0) is not int or not before - SLACK_US <= t0 <= after + SLACK_US:
        return gave_up(f"t0_utc_us {t0!r} outside the run, {before} to {after}")
    within = start.get("t0_utc_within_us")
    if type(within) is not int or not 0 <= within <= after - before + SLACK_US:
        return gave_up(f"t0_utc_within_us {within!r} longer than the run")
    return 0


def bare_case(cli, args, code_wanted, what):
    code, rows, err = run(cli, args)
    start = start_of(rows)
    if code != code_wanted or start is None or any(k in start for k in ANCHOR):
        return gave_up(f"{what}: exit {code} {start!r} {err!r}")
    return 0


def main(argv):
    if len(argv) < 3:
        print("usage: cli_clock.py <havne-cli> <recording>")
        return 2
    cli, recording = argv[1], argv[2]
    failed = live_case(cli)
    failed = failed or bare_case(
        cli, ["stream", "replay://" + recording + "?speed=max", "--count", "1"], 0,
        "a replay's start line carries an anchor")
    failed = failed or bare_case(
        cli, ["stream", "mock://?speed=2"], 3,
        "a refused URI's start line carries an anchor")
    if not failed:
        print("ok    a mock stream's start line anchors its clock, a replay's "
              "and a refused one's don't")
    return failed


if __name__ == "__main__":
    sys.exit(main(sys.argv))
